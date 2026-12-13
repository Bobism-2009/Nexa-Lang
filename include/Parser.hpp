#pragma once

#include "Lexer.hpp"
#include "Macros.hpp"
#include "Modules.hpp"
#include "Suggest.hpp"
#include "CInterop.hpp"
#include <string>
#include <vector>
#include <set>
#include <map>
#include <fstream>
#include <sstream>
#include <filesystem>
#include <stdexcept>
#include <cctype>
#include <algorithm>
#include <functional>

namespace nexa {

// AST node types - simple structure for our minimal grammar
struct AstNode {
    enum class Type { Include, CppHeaderInclude, IoPrint, IoPrintln, IoFlush, IoReadln, IoGetline, IoToInt, IoEof, MainFunction, Function, FnCall, Variable, Assignment, OsSystem, OsExec, OsGetenv, OsPlatform, OsExeDir, OsGetProcessId,
                      OsHideConsoleWindow, OsShowConsoleWindow, OsMinimizeConsoleWindow, OsMaximizeConsoleWindow,
                      OsMessageBox, OsGrepKeys, OsKeyPressed,
                      OsLock, OsShutdown, OsReboot, OsSuspend, OsLogout,
                      OsSetVolume, OsGetVolume, OsMute, OsUnmute, OsToggleMute,
                      OsSetBrightness, OsGetBrightness,
                      OsClipSet, OsClipGet,
                      OsType,
                      OsNotify, OsOpen, OsLoad, OsSave, OsPlay, OsSpawn, OsWait, OsKill,
                      OsInjectDll, OsInject, OsAllocConsole,
                      OsTempDir, OsArch, OsCpuCount, OsWhich, OsUnsetenv, OsExecutable, OsCwd, OsChdir,
                      OsInfo,
                      OsExit, OsHostname, OsLocalIp, OsUsername, OsHome, OsSetenv,
                      DllLoad, DllCall,
                      FileRead, FileWrite, FileAppend, FileExists, FileMkdir, FileCall,
                      RandomInt, RandomSeed, RandomCall,
                      MathCall, PhysicsCall, CryptoCall, HttpCall, TcpCall, UdpCall, UpnpCall, GfxCall, Gfx3dCall, UiCall, JsonCall, TermCall,
                      ResultMake,
                      StrMethod,
                      TimeSleep, TimeSeconds, TimeMilliseconds, TimeNowMs, TimeCall,
                      ThreadSpawn, ThreadJoin, ThreadWorker, ThreadRun, ThreadWorkerJoin, ThreadMutex, ThreadLock,
                      IfElse,
                      Switch,
                      SwitchCase,
                      While,
                      For,
                      ForIn,
                      Return,
                      Break,
                      Continue,
                      Defer,
                      Goto,
                      Label,
                      TryCatch,
                      Throw,
                      IncPost,
                      DecPost,
                      AssnAdd,
                      AssnSub,
                      AssnMul,
                      AssnDiv,
                      AssnMod,
                      AssnBitAnd,
                      AssnBitOr,
                      AssnBitXor,
                      AssnShl,
                      AssnShr,
                      Block,
                      ExprIntLiteral, ExprFloatLiteral, ExprCharLiteral, ExprBoolLiteral, ExprVarRef, ExprAdd, ExprSub, ExprMul, ExprDiv, ExprMod,
                      ExprBitAnd, ExprBitOr, ExprBitXor, ExprShl, ExprShr, ExprBitNot,
                      ExprArrayLiteral, ExprArrayIndex, ExprSlice,
                      ExprMapLiteral,  // {k: v, ...}: children are k0, v0, k1, v1, ...
                      ExprCast,
                      ExprAddrOf,
                      ExprDeref,
                      ExprNull,
                      ExprNew,
                      StmtDelete,
                      ExprSizeof,
                      CondEq, CondNe, CondLt, CondGt, CondLe, CondGe,
                      CondIn,   // x in [a, b, c] -- children[0] is x, the rest the list

                      CondAnd, CondOr, CondNot,
                      ExprTernary, ExprTry,
                      ExprLambda,
                      ExprCall,
                      ExprStructLit,
                      ExprEnumLit,   // Event.Click { x: 1, y: 2 }; value = enum, initValue = variant
                      ExprStringLiteral,
                      ExprLen, ExprBits,
                      ExprTrim,
                      AssnIndex,
                      AssnDeref,
                      StructDef,
                      EnumDef,
                      EnumVariant,   // one variant that holds fields; value = variant, paramNames/paramTypes = fields
                      ShapeDef,
                      TypeAlias,     // type Id = int; value = name, declType = the type it names
                      LetDestructure, // let Point { x, y } = p; value = Point, paramNames = fields, children[0] = p
                      MatchExpr,     // match (expr) { arms }; children[0] = scrutinee, children[1..] = MatchArm
                      MatchArm,      // Enum.Variant { fields } => { body }; caseIsEnum = true, value = enum, initValue = variant
                                     // _ => { body } (wildcard); value = "_"
                      MatchRange,    // a match arm's 1..9, 'a'..'z', 10.. or ..-1, among its paramDefaults;
                                     // children are the ends written, initValue says which: "both", "lo", "hi"
                      ExprMatch,     // let a = match (expr) { Enum.Variant => value, ... }; children as MatchExpr,
                                     // each MatchArm holds one child: its value
                      ExprMember,
                      AssnMember,
                      InlineCpp,
                      // inline_asm!: value is the text; paramNames / paramTypes the operands
                      // and their kinds (in, out, inout); initValue the clobbers, comma-
                      // separated; declType the dialect ("intel" or "att").
                      InlineAsm };
    Type type;
    std::string value;           // for Include path, CppHeaderInclude line, string literal, variable name, or TryCatch catch binding
    std::vector<AstNode> children;
    std::vector<std::string> paramNames;   // for Function: parameter names
    std::vector<std::string> paramTypes;   // for Function: "int", "string", or "" (default int)
    std::vector<bool> paramHasDefault;     // for Function: true if this param has a default
    std::vector<AstNode> paramDefaults;    // for Function: default expr when paramHasDefault[i]
    std::string initValue;       // for Variable: literal initializer value
    bool initIsInt = false;     // for Variable: true = int, false = string
    bool initFromReadln = false; // for Variable: true = io.readln()
    bool typeFromFields = false; // for Variable: no type written and the value reads a field;
                                 // the semantic pass types it from the struct declarations
    bool initFromDllLoad = false; // for Variable: true = dll.load("path")
    bool initFromArray = false;   // for Variable: true = array literal
    bool initFromFileRead = false; // for Variable: true = file.read()
    bool initUninitialized = false; // for Variable: true = let x; (defaults to int 0)
    bool initIsBool = false;       // for Variable: true = let x = true/false
    bool initIsFloat = false;      // for Variable: true = let x = 3.14
    bool initIsChar = false;       // for Variable: true = let x = 'a'
    std::string declType = "";  // for Variable: int/short/long/size_t (and unsigned), string, bool, float, char, or "" (inferred)
    bool isVarRef = false;      // for IoPrint/IoPrintln: true = print variable, false = print string
    bool caseIsString = false;  // for SwitchCase: true = case "str", false = case 42
    bool caseIsEnum = false;    // for SwitchCase: Enum.variant; value = enum name, initValue = variant
    // MatchArm: the arm is literal values (3 | 4 =>, 'a' =>, "yes" =>), kept in paramDefaults; value is
    // the pattern as written, for messages. An `if` guard, when written, is the last of paramDefaults.
    bool armIsLiteral = false;
    bool armHasGuard = false;
    // MatchArm: written Some { v } -- the names bind the variant's fields in order, not by name.
    bool armPositional = false;
    // A function literal: bit i set when parameter i was written with no type (it reads
    // as int, unless xs.filter(...) and its kin fill in the element type), and whether
    // the return type is to be worked out from its returns.
    unsigned lambdaUntyped = 0;
    bool lambdaInferRet = false;
    bool isConst = false;       // for Variable: true = let const x = ...
    bool isFixedArray = false;  // for Variable: true = let x: type[size]; (fixed-size buffer)
    bool isArrowMember = false; // for ExprMember: true = ptr->field, false = value.field
    std::string arraySize = ""; // for Variable: size for fixed array, e.g. "4080"
    std::string fnReturnType = ""; // Function / MainFunction: explicit ": type" before `{`; empty = infer from returns
    std::vector<std::string> typeParams; // fn first[T], struct Slot[T], or enum Option[T]; empty when none
    // fn paint[T: Drawable]: parallel to typeParams; empty string = no shape bound.
    std::vector<std::string> typeParamBounds;
    bool isExtern = false;         // Function: true = extern fn (C linkage declaration, no body)
    bool isVariadic = false;       // Function: true = trailing ... (C varargs)
    bool isPrivate = false;        // top-level priv, or a priv method / (with paramIsPrivate) field
    std::vector<bool> paramIsPrivate; // StructDef: true when field i was written priv
    std::string receiverType = ""; // Function: "struct:Point" when this is a method inside a struct
    // Source provenance, stamped by the parser on statements and on primary expressions.
    // Semantic checks that run after parsing (Transpiler::checkSemantics) report through
    // these, so a diagnosis can name the file and line even for nodes that came from an
    // included .nxa. 0/"" means "not stamped" — callers fall back to the nearest parent.
    size_t line = 0;
    std::string srcFile = "";
};

inline bool nexaIsIntegerType(const std::string& t) {
    return t == "int" || t == "unsigned int" || t == "short" || t == "unsigned short"
        || t == "long" || t == "unsigned long" || t == "size_t"
        || t == "char" || t == "unsigned char";
}

inline bool nexaIsNumericIntType(const std::string& t) {
    return nexaIsIntegerType(t) && t != "char";
}

// float / float64 are 64-bit (a C double); float32 is a real 32-bit float (a C float).
// float64 is accepted and stored as float, so the widths read as a pair. Everything
// that asks "is this a floating-point value" asks this.
inline bool nexaIsFloatType(const std::string& t) {
    return t == "float" || t == "float32";
}

// The float type of an arithmetic mix, as C has it: a float (64-bit) anywhere
// makes a float; otherwise a float32 makes a float32. "" when neither side is
// a float, and the integer rules decide.
inline std::string nexaFloatMix(const std::string& a, const std::string& b) {
    if (a == "float" || b == "float") return "float";
    if (a == "float32" || b == "float32") return "float32";
    return "";
}

// Conversion rank of an integer type, ordered so that the higher-ranked operand of a binary
// integer operation is never a narrower type than the one the operation really has in C++.
// Deliberately coarser than C++'s own rank: `long` and `size_t` are different widths on LP64
// and LLP64, so this is the order that holds on every target Nexa emits for rather than the
// one a single ABI would give. A non-integer type ranks 0, so callers can pass anything.
//   0  char/short and their unsigned forms - integer-promoted to int before the operation
//   1  int
//   2  unsigned int
//   3  long
//   4  unsigned long
//   5  size_t - unsigned, and at least as wide as unsigned long on every supported target
inline int nexaIntConversionRank(const std::string& t) {
    if (t == "int") return 1;
    if (t == "unsigned int") return 2;
    if (t == "long") return 3;
    if (t == "unsigned long") return 4;
    if (t == "size_t") return 5;
    return 0;
}

// Type of `a <op> b` for the arithmetic and bitwise operators: Nexa's stand-in for C++'s
// usual arithmetic conversions. Pass the same type twice for a unary operator, whose result
// is just its promoted operand.
//
// One case is approximate. `long <op> unsigned int` is `long` here, which is exact on LP64
// (long is 64-bit, so it absorbs every unsigned int) but is really `unsigned long` on LLP64,
// where the two are both 32 bits. The two answers have the same width on that target, so
// nothing truncates; only the modelled signedness differs.
inline std::string nexaArithIntResultType(const std::string& a, const std::string& b) {
    const int ra = nexaIntConversionRank(a);
    const int rb = nexaIntConversionRank(b);
    switch (ra > rb ? ra : rb) {
        case 5: return "size_t";
        case 4: return "unsigned long";
        case 3: return "long";
        case 2: return "unsigned int";
        default: return "int";
    }
}

inline bool nexaIsSliceType(const std::string& t) {
    return t.size() >= 2 && t[0] == '[' && t[1] == ']';
}

inline std::string nexaSliceElem(const std::string& t) {
    return nexaIsSliceType(t) ? t.substr(2) : std::string();
}

inline bool nexaIsMapType(const std::string& t) {
    return t.size() >= 4 && t.compare(0, 4, "map[") == 0;
}

inline bool nexaIsResultType(const std::string& t) {
    return t.size() >= 8 && t.compare(0, 7, "Result[") == 0 && t.back() == ']';
}

inline std::string nexaResultInner(const std::string& t) {
    return nexaIsResultType(t) ? t.substr(7, t.size() - 8) : std::string();
}

inline std::string nexaMakeResultType(const std::string& inner) {
    return "Result[" + inner + "]";
}

// A tuple's struct as it is written: struct:__tup2[int,string] (or __tup2[int,string])
// is (int, string). Text with no tuple in it is unchanged.
inline std::string nexaTupleText(std::string s) {
    size_t at;
    while ((at = s.find("__tup")) != std::string::npos) {
        size_t start = at;
        if (start >= 7 && s.compare(start - 7, 7, "struct:") == 0) start -= 7;
        size_t i = at + 5;
        while (i < s.size() && s[i] >= '0' && s[i] <= '9') i++;
        if (i == at + 5 || i >= s.size() || s[i] != '[') break;
        std::string inner;
        int depth = 0;
        size_t j = i + 1;
        for (; j < s.size(); j++) {
            const char c = s[j];
            if (c == '[') depth++;
            else if (c == ']') { if (!depth) break; depth--; }
            if (c == ',' && !depth) { inner += ", "; continue; }
            inner += c;
        }
        if (j >= s.size()) break;
        s.replace(start, j + 1 - start, "(" + inner + ")");
    }
    return s;
}

// Slot[int] / Option[int] → Slot / Option. A name with no '[' is unchanged.
inline std::string nexaTypeAppBase(const std::string& name) {
    size_t br = name.find('[');
    return br == std::string::npos ? name : name.substr(0, br);
}

inline bool nexaSplitMapType(const std::string& t, std::string& key, std::string& val) {
    if (!nexaIsMapType(t)) return false;
    int depth = 0;
    for (size_t i = 4; i < t.size(); i++) {
        if (t[i] == '[') depth++;
        else if (t[i] == ']') {
            if (depth == 0) {
                key = t.substr(4, i - 4);
                val = t.substr(i + 1);
                return !key.empty() && !val.empty();
            }
            depth--;
        }
    }
    return false;
}

inline bool nexaIsFnType(const std::string& t) {
    return t.size() >= 3 && t.compare(0, 3, "fn(") == 0;
}

inline std::string nexaMakeFnType(const std::vector<std::string>& params, const std::string& ret) {
    std::string s = "fn(";
    for (size_t i = 0; i < params.size(); i++) {
        if (i) s += ",";
        s += params[i];
    }
    s += "):";
    s += ret.empty() ? "int" : ret;
    return s;
}

inline bool nexaSplitFnType(const std::string& t, std::vector<std::string>& params, std::string& ret) {
    if (!nexaIsFnType(t)) return false;
    params.clear();
    size_t i = 3;
    int depth = 1;
    size_t start = 3;
    while (i < t.size() && depth > 0) {
        char c = t[i];
        if (c == '(') depth++;
        else if (c == ')') {
            depth--;
            if (depth == 0) {
                if (i > start) params.push_back(t.substr(start, i - start));
                i++;
                break;
            }
        } else if (c == ',' && depth == 1) {
            params.push_back(t.substr(start, i - start));
            start = i + 1;
        }
        i++;
    }
    if (depth != 0 || i >= t.size() || t[i] != ':') return false;
    ret = t.substr(i + 1);
    return !ret.empty();
}

class Parser {
public:
    Parser(std::vector<Token> tokens, Modules& modules,
           const std::string& currentFilePath = "",
           std::set<std::string>* includedFiles = nullptr,
           const std::vector<std::string>* packagePaths = nullptr,
           const std::string& filePrefix = "",
           std::map<std::string, std::string>* filePrefixes = nullptr,
           std::map<std::string, std::string>* sharedExports = nullptr,
           NexaMacroCache* macroCache = nullptr)
        : tokens_(std::move(tokens)), modules_(modules), pos_(0),
          currentFilePath_(currentFilePath), includedFiles_(includedFiles),
          packagePaths_(packagePaths), filePrefix_(filePrefix),
          filePrefixes_(filePrefixes), sharedExports_(sharedExports), macroCache_(macroCache) {
        if (!filePrefixes_) filePrefixes_ = &ownedPrefixes_;
        if (!sharedExports_) sharedExports_ = &ownedExports_;
        if (!macroCache_) macroCache_ = &ownedMacroCache_;
    }

    // Option[T] is built in. A file that names Option -- or calls Some(x), m.get(k),
    // xs.first() or xs.last() -- and declares
    // no Option of its own reads enum Option[T] { Some { value: T; }; None; } as if it
    // were written first; the entry file then puts that enum in the program once. A
    // program that never names it is unchanged. Some(x) stays a call when the file has
    // a fn Some, and None stays a name when the file declares one.
    static constexpr const char* kBuiltinOption = "enum Option[T] { Some { value: T; }; None; }";
    // The struct behind a tuple of n parts, noted so the program gets it.
    std::string tupleStructName(size_t n) {
        modules_.tupleArities.insert(n);
        return "__tup" + std::to_string(n);
    }
    // struct __tup2[A0, A1] { _0: A0; _1: A1; }, parsed as the program's own.
    AstNode parseTupleStruct(size_t n) {
        std::string src = "struct __tup" + std::to_string(n) + "[";
        for (size_t i = 0; i < n; i++) src += (i ? ", A" : "A") + std::to_string(i);
        src += "] {";
        for (size_t i = 0; i < n; i++) src += " _" + std::to_string(i) + ": A" + std::to_string(i) + ";";
        src += " }";
        std::vector<Token> saved = std::move(tokens_);
        const size_t savedPos = pos_;
        tokens_ = Lexer(src).tokenize();
        pos_ = 0;
        AstNode node = parseStruct();
        tokens_ = std::move(saved);
        pos_ = savedPos;
        return node;
    }
    void noteBuiltinOption() {
        bool named = false, own = false, fnSome = false, nameNone = false;
        for (size_t i = 0; i < tokens_.size(); i++) {
            const Token& t = tokens_[i];
            if (t.type != TokenType::Identifier) continue;
            const TokenType prev = i ? tokens_[i - 1].type : TokenType::Eof;
            const TokenType next = i + 1 < tokens_.size() ? tokens_[i + 1].type : TokenType::Eof;
            if (t.value == "Option") {
                named = true;
                if (prev == TokenType::Enum || prev == TokenType::Struct ||
                    (prev == TokenType::Identifier && tokens_[i - 1].value == "type")) own = true;
            } else if ((t.value == "get" || t.value == "first" || t.value == "last" || t.value == "find") &&
                       prev == TokenType::Dot && next == TokenType::LParen) {
                named = true;  // m.get(k), xs.first(), xs.last(), xs.find(f) answer an Option
            } else if (t.value == "Some") {
                if (next == TokenType::LParen) named = true;
                if (prev == TokenType::Fn) fnSome = true;
            } else if (t.value == "os") {
                // let os = ..., fn f(os: ...), for (os in ...): a file that does not
                // include <std/os> may name its own os, and os.filter(...) is a method.
                if (prev == TokenType::Let || prev == TokenType::Const ||
                    ((prev == TokenType::LParen || prev == TokenType::Comma) && next == TokenType::Colon) ||
                    (prev == TokenType::LParen && i + 1 < tokens_.size() && tokens_[i + 1].value == "in")) osName_ = true;
            } else if (t.value == "None") {
                if (prev != TokenType::Dot && next != TokenType::Dot && prev != TokenType::LBrace &&
                    prev != TokenType::Semicolon && prev != TokenType::RBrace) named = true;  // not a variant: enum M { None; }
                if (prev == TokenType::Let || prev == TokenType::Const || prev == TokenType::Fn ||
                    ((prev == TokenType::LParen || prev == TokenType::Comma) && next == TokenType::Colon)) nameNone = true;
            }
        }
        optionBuiltin_ = named && !own;
        someBuiltin_ = optionBuiltin_ && !fnSome;
        noneBuiltin_ = optionBuiltin_ && !nameNone;
        if (optionBuiltin_) {
            parseBuiltinOption();
            modules_.builtinOption = true;
        }
    }
    // Parses the built-in enum as this file's own: its fields are known to Option.Some { ... }.
    AstNode parseBuiltinOption() {
        std::vector<Token> saved = std::move(tokens_);
        const size_t savedPos = pos_;
        tokens_ = Lexer(kBuiltinOption).tokenize();
        pos_ = 0;
        AstNode node = parseEnum();
        tokens_ = std::move(saved);
        pos_ = savedPos;
        return node;
    }

    std::vector<AstNode> parse() {
        try {
            if (!tokensExpanded_) expandFileMacros(tokens_, currentFilePath_);
            applyCMains();
            noteBuiltinOption();
            std::vector<AstNode> ast = parseProgram();
            if (filePrefix_.empty() && modules_.builtinOption) {
                bool declared = false;
                for (const AstNode& n : ast) {
                    if ((n.type == AstNode::Type::EnumDef || n.type == AstNode::Type::StructDef) &&
                        (n.value == "Option" || (n.value.size() > 7 && n.value.compare(n.value.size() - 7, 7, ".Option") == 0))) {
                        declared = true;
                    }
                }
                if (!declared) ast.insert(ast.begin(), parseBuiltinOption());
            }
            if (filePrefix_.empty() && !modules_.tupleArities.empty()) {
                std::vector<AstNode> tuples;
                for (size_t n : modules_.tupleArities) tuples.push_back(parseTupleStruct(n));
                ast.insert(ast.begin(), std::make_move_iterator(tuples.begin()), std::make_move_iterator(tuples.end()));
            }
            // A shape may be named before it is written. Those uses parsed as
            // struct:Name; now that every shape is known, they become shape:Name.
            // This happens before an included file's names are prefixed, while
            // the names are still the ones this file wrote.
            if (!shapeNames_.empty()) retagShapes(ast);
            if (!filePrefix_.empty()) qualifyIncluded(ast);
            // After every include has registered prefix.name exports, rewrite
            // bare uses (state.L written as L, workspace.fn as fn) in one pass
            // so include order does not matter and shared helpers work.
            if (filePrefix_.empty()) rewriteImportedUses(ast);
            if (filePrefix_.empty()) hoistForwardGlobals(ast);
            return ast;
        } catch (const std::runtime_error& e) {
            const std::string msg = e.what();
            if (!currentFilePath_.empty() && msg.find(currentFilePath_) == std::string::npos) {
                throw std::runtime_error(currentFilePath_ + ": " + msg);
            }
            throw;
        }
    }

    std::vector<AstNode> parseProgram() {
        std::vector<AstNode> ast;
        while (pos_ < tokens_.size()) {
            const Token& t = peek();
            if (t.type == TokenType::Eof) break;
            // An empty statement, as in C: a lone ';' (or ';;'), such as the one left
            // after a macro that expands to nothing (_Pragma, an empty #define).
            if (t.type == TokenType::Semicolon) { advance(); continue; }
            const size_t stmtLine = t.line;
            const size_t stampFrom = ast.size();
            if (t.type == TokenType::Include) {
                std::vector<AstNode> incNodes = parseInclude();
                noteTypeDefs(incNodes);
                noteModuleTypes();
                for (AstNode& n : incNodes) ast.push_back(std::move(n));
            } else if (t.type == TokenType::Extern) {
                ast.push_back(parseExternFunction());
            } else if (t.type == TokenType::Identifier && t.value == "priv" && looksLikePrivDecl()) {
                // `priv` is a word only before a top-level declaration, so a
                // variable named priv still parses as it always has.
                ast.push_back(parsePrivDecl());
            } else if (t.type == TokenType::Fn) {
                if (pos_ + 1 < tokens_.size() && tokens_[pos_ + 1].type == TokenType::Main) {
                    ast.push_back(parseMainFunction());
                } else {
                    ast.push_back(parseFunction());
                }
            } else if (t.type == TokenType::Struct) {
                ast.push_back(parseStruct());
            } else if (t.type == TokenType::Enum) {
                ast.push_back(parseEnum());
            } else if (t.type == TokenType::Identifier && t.value == "shape" &&
                       pos_ + 2 < tokens_.size() &&
                       tokens_[pos_ + 1].type == TokenType::Identifier &&
                       tokens_[pos_ + 2].type == TokenType::LBrace) {
                // `shape` is a word only in this position, so a variable or a
                // function of that name still parses as it always has.
                ast.push_back(parseShape());
            } else if (t.type == TokenType::Identifier && t.value == "type" &&
                       pos_ + 2 < tokens_.size() &&
                       tokens_[pos_ + 1].type == TokenType::Identifier &&
                       (tokens_[pos_ + 2].type == TokenType::Assign ||
                        tokens_[pos_ + 2].type == TokenType::LBracket)) {
                // `type` is a word only here, so os.type and a variable named
                // type still parse as they always have. type Dict[T] = ... too.
                ast.push_back(parseTypeAlias());
            } else if (t.type == TokenType::Let) {
                ast.push_back(parseVariable());
            } else if (t.type == TokenType::InlineAsmBlock) {
                ast.push_back(parseInlineAsm(true));
            } else if (t.type == TokenType::InlineCppBlock) {
                if (!modules_.inlineEnabled()) {
                    throw std::runtime_error("inline_cpp! requires #include <std/inline> at line " + std::to_string(t.line));
                }
                modules_.noteInlineCppBlock(peek().value);
                const Token& tok = peek();
                std::string body = tok.value;
                advance();
                AstNode node{AstNode::Type::InlineCpp, "", {}};
                node.value = std::move(body);
                ast.push_back(std::move(node));
                if (peek().type == TokenType::Semicolon) advance();
            } else {
                throw std::runtime_error(unexpectedToken(t));
            }
            for (size_t i = stampFrom; i < ast.size(); ++i) {
                stampSourceLoc(ast[i], stmtLine);
                if (filePrefix_.empty()) noteEntryOwns(ast[i]);
            }
        }
        return ast;
    }

    void noteEntryOwns(const AstNode& n) {
        if (n.type == AstNode::Type::Function || n.type == AstNode::Type::MainFunction ||
            n.type == AstNode::Type::Variable || n.type == AstNode::Type::StructDef ||
            n.type == AstNode::Type::EnumDef || n.type == AstNode::Type::ShapeDef ||
            n.type == AstNode::Type::TypeAlias) {
            if (bareName(n.value)) entryOwns_.insert(n.value);
        }
    }

private:
    // Record where a node came from. Nodes parsed out of an #include'd .nxa are stamped by
    // that file's sub-parser first, so an already-stamped node keeps its own origin.
    void stampSourceLoc(AstNode& n, size_t line) {
        if (n.line != 0) return;
        n.line = line;
        n.srcFile = currentFilePath_;
    }

    // A function may use a global written further down its file, or one from a
    // module that includes this one back (a.nxa and b.nxa each reading the
    // other's state). C++ wants the variable first, so each such global moves up
    // to just before the first top-level item that names it, along with any
    // later global its own initializer reads. A program with no such use keeps
    // its order, and its C++, exactly. Never across file-scope inline_cpp!,
    // which may define what an initializer calls.
    static void hoistForwardGlobals(std::vector<AstNode>& ast) {
        std::map<std::string, size_t> globalAt;
        for (size_t i = 0; i < ast.size(); i++) {
            if (ast[i].type == AstNode::Type::Variable) globalAt.emplace(ast[i].value, i);
        }
        if (globalAt.empty()) return;
        // The globals each top-level item names: as a plain name, or as mod.name
        // when the module was still being read where the use was written.
        std::vector<std::set<size_t>> uses(ast.size());
        std::function<void(const AstNode&, std::set<size_t>&)> walk = [&](const AstNode& n, std::set<size_t>& into) {
            switch (n.type) {
                case AstNode::Type::ExprStringLiteral:
                case AstNode::Type::ExprCharLiteral:
                case AstNode::Type::ExprIntLiteral:
                case AstNode::Type::ExprFloatLiteral:
                case AstNode::Type::ExprBoolLiteral:
                case AstNode::Type::InlineCpp:
                    return;
                default:
                    break;
            }
            if (!n.value.empty()) {
                auto it = globalAt.find(n.value);
                if (it != globalAt.end()) into.insert(it->second);
            }
            if (n.type == AstNode::Type::ExprMember && !n.isArrowMember && n.children.size() == 1 &&
                n.children[0].type == AstNode::Type::ExprVarRef) {
                auto it = globalAt.find(n.children[0].value + "." + n.value);
                if (it != globalAt.end()) into.insert(it->second);
            }
            for (const AstNode& c : n.children) walk(c, into);
            for (const AstNode& d : n.paramDefaults) walk(d, into);
        };
        for (size_t i = 0; i < ast.size(); i++) {
            for (const AstNode& c : ast[i].children) walk(c, uses[i]);
            for (const AstNode& d : ast[i].paramDefaults) walk(d, uses[i]);
            uses[i].erase(i);
        }
        // How high each global may go: not above the last inline_cpp! before it.
        std::vector<size_t> floor(ast.size(), 0), target(ast.size());
        size_t lastCpp = 0;
        for (size_t i = 0; i < ast.size(); i++) {
            target[i] = i;
            floor[i] = lastCpp;
            if (ast[i].type == AstNode::Type::InlineCpp) lastCpp = i + 1;
        }
        bool moved = false;
        for (bool changed = true; changed;) {
            changed = false;
            for (size_t i = 0; i < ast.size(); i++) {
                const size_t at = target[i];
                for (size_t g : uses[i]) {
                    const size_t want = std::max(at, floor[g]);
                    if (want < target[g]) {
                        target[g] = want;
                        changed = moved = true;
                    }
                }
            }
        }
        if (!moved) return;
        // Each hoisted global lands just before the item at its target, in the
        // order the globals were written -- except that one whose initializer
        // reads another landing at the same spot comes after it.
        std::vector<std::vector<size_t>> before(ast.size());
        for (size_t i = 0; i < ast.size(); i++) {
            if (target[i] != i) before[target[i]].push_back(i);
        }
        std::vector<AstNode> out;
        out.reserve(ast.size());
        std::vector<char> placed(ast.size(), 0);
        std::function<void(size_t, size_t)> place = [&](size_t g, size_t spot) {
            if (placed[g]) return;
            placed[g] = 1;
            for (size_t d : uses[g]) {
                if (target[d] == spot && d != spot) place(d, spot);
            }
            out.push_back(std::move(ast[g]));
        };
        for (size_t i = 0; i < ast.size(); i++) {
            for (size_t g : before[i]) place(g, i);
            if (target[i] == i && !placed[i]) {
                placed[i] = 1;
                out.push_back(std::move(ast[i]));
            }
        }
        ast = std::move(out);
    }

    std::vector<Token> tokens_;
    Modules& modules_;
    size_t pos_;
    std::string currentFilePath_;
    std::set<std::string>* includedFiles_;
    const std::vector<std::string>* packagePaths_;
    // An included .nxa is named by its file (or by `as`), so its functions,
    // structs, enums and globals are prefix.name. The entry file has no prefix
    // and its names stay bare. The maps are shared across every nested include.
    std::string filePrefix_;
    std::map<std::string, std::string> ownedPrefixes_;
    std::map<std::string, std::string>* filePrefixes_;
    // bare name -> "prefix.name" for every included declaration. Empty value
    // means two files exported the same bare name (ambiguous; leave the use).
    std::map<std::string, std::string> ownedExports_;
    std::map<std::string, std::string>* sharedExports_;
    // #define (see Macros.hpp): every included .nxa's expanded tokens and the macros it
    // leaves defined, shared across nested includes. tokensExpanded_ says this file's
    // tokens came from there, already expanded.
    NexaMacroCache ownedMacroCache_;
    NexaMacroCache* macroCache_;
    bool tokensExpanded_ = false;
    // Names the entry file itself declared (bare). They win over exports.
    std::set<std::string> entryOwns_;
    std::set<std::string> ownFns_, ownStructs_, ownEnums_, ownGlobals_, ownShapes_, ownAliases_;
    std::set<std::string> structNames_;
    std::map<std::string, std::set<std::string>> structFieldNames_;
    std::set<std::string> enumNames_;
    // Option[T] is built in (see noteBuiltinOption): this file reads it, Some(x) is
    // Option.Some { value: x }, and a bare None is Option.None.
    bool optionBuiltin_ = false;
    bool someBuiltin_ = false;
    bool noneBuiltin_ = false;
    bool osName_ = false;  // the file declares a name os (noteBuiltinOption)
    bool osIsModule() const { return modules_.hasOs() || !osName_; }
    // type Id = int: Id stands for int everywhere a type is written. Expanded
    // here so the rest of the compiler never sees the alias.
    std::map<std::string, std::string> typeAliases_;
    // type Dict[T] = map[string]T: Dict[int] expands to map[string]int here.
    struct GenericTypeAlias {
        std::vector<std::string> typeParams;
        std::string body;
    };
    std::map<std::string, GenericTypeAlias> genericTypeAliases_;
    std::string definingAlias_;
    // Variant -> fields, only for a variant that holds some. A plain Color.Red
    // is not in here, so a '{' after it is still not part of the value.
    std::map<std::string, std::map<std::string, std::vector<std::pair<std::string, std::string>>>> enumFields_;
    std::set<std::string> shapeNames_;
    // struct Slot[T] / enum Option[T] remember T so a later Slot[int] or Option[int]
    // is that type. A name with no [T] is not here, so a '[' after it is still a
    // fixed array (or an index).
    std::map<std::string, std::vector<std::string>> structTypeParams_;
    std::map<std::string, std::vector<std::string>> enumTypeParams_;
    // Type names of the function or struct currently being parsed.
    // Empty for every other type, so a program with no [T] parses as before.
    std::set<std::string> typeParamScope_;
    // Recursive-descent depth across expressions and statement bodies combined.
    // Without a cap, pathological nesting (hundreds of parens or braces)
    // overflows the C++ stack and segfaults the compiler instead of erroring.
    int nestDepth_ = 0;
    static constexpr int kMaxNestDepth = 256;
    struct NestGuard {
        Parser& p;
        NestGuard(Parser& p_, size_t line) : p(p_) {
            if (++p.nestDepth_ > kMaxNestDepth) {
                throw std::runtime_error("Code is nested too deeply (limit " +
                    std::to_string(kMaxNestDepth) + " levels) at line " + std::to_string(line));
            }
        }
        ~NestGuard() { --p.nestDepth_; }
    };

    static bool exprProducesString(const AstNode& e) {
        if (e.type == AstNode::Type::OsInfo) {
            const std::string& m = e.value;
            return m == "shell" || m == "newline" || m == "path_sep" || m == "lang"
                || m == "config_dir" || m == "cache_dir" || m == "desktop" || m == "endian";
        }
        if (e.type == AstNode::Type::OsGetenv || e.type == AstNode::Type::OsExec || e.type == AstNode::Type::OsPlatform || e.type == AstNode::Type::OsExeDir || e.type == AstNode::Type::OsExecutable || e.type == AstNode::Type::OsTempDir || e.type == AstNode::Type::OsArch || e.type == AstNode::Type::OsWhich || e.type == AstNode::Type::OsCwd || e.type == AstNode::Type::OsHostname || e.type == AstNode::Type::OsLocalIp || e.type == AstNode::Type::OsUsername || e.type == AstNode::Type::OsHome || e.type == AstNode::Type::OsGrepKeys || e.type == AstNode::Type::OsClipGet || e.type == AstNode::Type::OsLoad || e.type == AstNode::Type::ExprStringLiteral || e.type == AstNode::Type::FileRead || e.type == AstNode::Type::IoReadln || e.type == AstNode::Type::IoGetline || e.type == AstNode::Type::ExprTrim || e.type == AstNode::Type::CryptoCall) return true;
        if (e.type == AstNode::Type::JsonCall && e.value == "stringify") return true;
        if (e.type == AstNode::Type::ExprCast && e.value == "string") return true;
        // tcp.recv hands back the bytes it read; every other tcp.* call is an
        // int -- a handle, a byte count, or a 1/0.
        if (e.type == AstNode::Type::TcpCall) return e.value == "recv";
        // udp.recv is the same, and udp.sender is the address it came from.
        if (e.type == AstNode::Type::UdpCall) return e.value == "recv" || e.value == "sender";
        if (e.type == AstNode::Type::UpnpCall) return e.value == "external_ip";
        if (e.type == AstNode::Type::FileCall) {
            const std::string& m = e.value;
            return m == "cwd" || m == "abspath" || m == "join" || m == "dirname" || m == "basename" || m == "extension" || m == "stem";
        }
        if (e.type == AstNode::Type::StrMethod) {
            const std::string& m = e.value;
            return m == "upper" || m == "lower" || m == "trim" || m == "replace" ||
                   m == "substring" || m == "repeat" || m == "__fmt";
        }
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

    const Token& peek() const {
        if (pos_ >= tokens_.size()) return tokens_.back();
        return tokens_[pos_];
    }

    const Token& advance() {
        if (pos_ < tokens_.size()) pos_++;
        return tokens_[pos_ - 1];
    }

    bool match(TokenType type) {
        if (pos_ < tokens_.size() && tokens_[pos_].type == type) {
            advance();
            return true;
        }
        return false;
    }

    static std::string trimIncludeRaw(std::string s) {
        while (!s.empty() && (s.back() == '\r' || s.back() == ' ' || s.back() == '\t')) s.pop_back();
        size_t i = 0;
        while (i < s.size() && (s[i] == ' ' || s[i] == '\t')) i++;
        return s.substr(i);
    }

    static bool isCppHeaderIncludePath(const std::string& path) {
        size_t dot = path.rfind('.');
        if (dot == std::string::npos || dot + 1 >= path.size()) return false;
        std::string ext = path.substr(dot);
        for (char& c : ext) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        return ext == ".h" || ext == ".hpp" || ext == ".hxx" || ext == ".hh";
    }

    static bool isCxxSourcePath(const std::string& path) {
        const size_t dot = path.rfind('.');
        if (dot == std::string::npos) return false;
        std::string ext = path.substr(dot);
        for (char& c : ext) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        return ext == ".cpp" || ext == ".cc" || ext == ".cxx" || ext == ".c++";
    }

    // The C++ source beside a header (lib.cpp for lib.hpp or lib.h); "" when none.
    static std::string cxxSourceBeside(const std::string& header) {
        std::error_code ec;
        for (const char* e : {".cpp", ".cc", ".cxx"}) {
            const std::filesystem::path p = std::filesystem::path(header).replace_extension(e);
            if (std::filesystem::is_regular_file(p, ec)) return std::filesystem::absolute(p, ec).string();
        }
        return "";
    }

    // A C++ file the program includes that throws, catches or asks for a type at run
    // time needs the program built with exceptions and RTTI (see noteCxxRuntime). The
    // files it includes in quotes are read the same way. A library it includes that is
    // not read -- neither standard nor a .h (<boost/asio.hpp>) -- may throw where NexaC
    // cannot see, so the program's try/catch keeps C++'s exceptions (noteThrowingHeader).
    void noteCxxFile(const std::string& path) {
        std::set<std::string> seen;
        noteCxxFileIn(path, seen);
    }
    void noteCxxFileIn(const std::string& path, std::set<std::string>& seen) {
        namespace fs = std::filesystem;
        std::error_code ec;
        const std::string key = fs::absolute(path, ec).lexically_normal().string();
        if (!seen.insert(key).second) return;
        const std::string code = cinterop::blankComments(cinterop::readFile(path));
        bool needs = false;
        cinterop::forEachWord(code, [&](const std::string& w, size_t) {
            if (w == "throw" || w == "try" || w == "catch" || w == "dynamic_cast" || w == "typeid") needs = true;
        });
        if (needs) modules_.noteCxxRuntime();
        auto readOnly = [](const std::string& h) {
            const bool bare = !h.empty() && h.find_first_of("./") == std::string::npos;
            return bare || (h.size() > 2 && h.compare(h.size() - 2, 2, ".h") == 0);
        };
        size_t i = 0;
        while (i < code.size()) {
            size_t e = code.find('\n', i);
            if (e == std::string::npos) e = code.size();
            size_t j = code.find_first_not_of(" \t", i);
            if (j < e && code[j] == '#') {
                j = code.find_first_not_of(" \t", j + 1);
                if (j < e && code.compare(j, 7, "include") == 0) {
                    j = code.find_first_not_of(" \t", j + 7);
                    if (j < e && (code[j] == '"' || code[j] == '<')) {
                        const size_t k = code.find(code[j] == '"' ? '"' : '>', j + 1);
                        const std::string h = k < e ? code.substr(j + 1, k - j - 1) : std::string();
                        const fs::path local = fs::path(path).parent_path() / h;
                        if (code[j] == '"' && !h.empty() && fs::is_regular_file(local, ec)) {
                            noteCxxFileIn(local.string(), seen);
                        } else if (!readOnly(h)) {
                            modules_.noteThrowingHeader();
                        }
                    } else if (j < e) {
                        modules_.noteThrowingHeader();  // #include MACRO
                    }
                }
            }
            i = e + 1;
        }
    }

    // <file>.main( of a C file with its own main, from here on: a call of the symbol
    // that main was compiled as.
    void applyCMains() {
        const auto& mains = modules_.cMains();
        if (mains.empty()) return;
        for (size_t i = pos_; i + 3 < tokens_.size(); i++) {
            // main.c's is main.main(): "main" is a token of its own.
            const bool name = tokens_[i].type == TokenType::Identifier || tokens_[i].type == TokenType::Main;
            if (!name || tokens_[i + 1].type != TokenType::Dot ||
                tokens_[i + 2].value != "main" || tokens_[i + 3].type != TokenType::LParen) continue;
            if (i > 0 && tokens_[i - 1].type == TokenType::Dot) continue;  // x.game.main(): not this
            auto it = mains.find(tokens_[i].value);
            if (it == mains.end()) continue;
            tokens_[i].type = TokenType::Identifier;
            tokens_[i].value = it->second;
            tokens_.erase(tokens_.begin() + static_cast<long>(i) + 1, tokens_.begin() + static_cast<long>(i) + 3);
        }
    }

    // A C file's own main: compiled under a name of its own, since the program's main
    // is Nexa's, and declared for the program to call as <file>.main(). Returns the
    // declaration ("" when the file has no main).
    std::string adoptCMain(const std::string& source, const std::string& mainHead) {
        namespace fs = std::filesystem;
        if (mainHead.empty()) {
            modules_.addCUnit(source, "");
            return "";
        }
        const std::string stem = fs::path(source).stem().string();
        if (!isNexaIdent(stem) || isStdCallPrefix(stem)) {
            throw std::runtime_error(fs::path(source).filename().string() +
                " has a main, which a Nexa program calls by the file's name -- " + stem +
                ".main() -- and '" + stem + "' cannot be one; rename the file");
        }
        const std::string sym = "__nexa_c_" + stem + "_main";
        modules_.addCUnit(source, "#define main " + sym + "\n#line 1 \"" + fs::path(source).generic_string() + "\"\n" +
                                      cinterop::readFile(source));
        modules_.addCMain(stem, sym);
        applyCMains();
        std::string decl = mainHead;
        size_t at = std::string::npos;
        cinterop::forEachWord(decl, [&](const std::string& w, size_t off) {
            if (w == "main" && at == std::string::npos) at = off;
        });
        if (at != std::string::npos) decl.replace(at, 4, sym);
        return decl + ";\n";
    }

    // A C++ header's .cpp beside it: compiled on its own and linked in.
    void includeCxxSourceBeside(const std::string& header) {
        const std::string src = cxxSourceBeside(header);
        if (src.empty()) return;
        if (includedFiles_) includedFiles_->insert(src);
        noteCxxFile(src);
        modules_.addCUnit(src, "", true);
    }

    static bool isCSourcePath(const std::string& path) {
        return path.size() > 2 && (path.compare(path.size() - 2, 2, ".c") == 0 || path.compare(path.size() - 2, 2, ".C") == 0);
    }

    // A quoted C file, header or source: compiled as C, seen by the program as
    // declarations under extern "C" (see CInterop.hpp). Returns false for a header
    // that is C++, or written for C++ too (it mentions __cplusplus): that one is
    // included as it is, and only its .c beside it, if it has one, is compiled.
    bool includeCFile(const std::string& absPath, bool isSource, std::vector<AstNode>& out) {
        namespace fs = std::filesystem;
        std::error_code ec;
        fs::path header = absPath, source;
        if (isSource) {
            source = absPath;
            header = fs::path(absPath).replace_extension(".h");
            if (!fs::is_regular_file(header, ec)) header.clear();
        } else {
            const fs::path c = fs::path(absPath).replace_extension(".c");
            if (fs::is_regular_file(c, ec)) source = c;
        }
        const std::string viewOf = header.empty() ? absPath : fs::absolute(header, ec).string();
        bool cHeader = true, cppHeader = false;
        if (!header.empty()) {
            const std::string text = cinterop::readFile(viewOf);
            // Declarations that read as C, made by a lib.cpp: they are C++'s.
            cppHeader = cinterop::looksLikeCpp(text) || (source.empty() && !cxxSourceBeside(viewOf).empty());
            cHeader = !cppHeader && text.find("__cplusplus") == std::string::npos;
        }
        // A .c beside a C++ header is not that header's: nothing to compile.
        std::string mainDecl;
        if (!source.empty() && !cppHeader) {
            const std::string s = fs::absolute(source, ec).string();
            if (includedFiles_) includedFiles_->insert(s);
            cinterop::View probe;
            std::set<std::string> probeSeen;
            cinterop::buildView(fs::path(s).generic_string(), false, probeSeen, probe);
            mainDecl = adoptCMain(s, probe.mainHead);
        }
        if (!cHeader) {
            if (!mainDecl.empty()) out.push_back({AstNode::Type::CppHeaderInclude, "extern \"C\" " + mainDecl, {}});
            return false;
        }
        if (viewOf != absPath && includedFiles_) {
            if (includedFiles_->count(viewOf)) return true;  // its header was included already
            includedFiles_->insert(viewOf);
        }
        cinterop::View v;
        std::set<std::string> seen;
        cinterop::buildView(fs::path(viewOf).generic_string(), !header.empty() || !isSource, seen, v);
        v.decl += mainDecl;
        for (const cinterop::Unit& u : v.units) modules_.addCUnit(fs::path(u.path).string(), u.text);
        for (const std::string& f : seen) {
            if (includedFiles_) includedFiles_->insert(fs::path(f).string());
        }
        modules_.noteLocalHeader();
        out.push_back({AstNode::Type::CppHeaderInclude, cinterop::wrap(v), {}});
        return true;
    }

    // C/C++ std headers with no extension: #include <cstring>
    static bool isBareCppStdHeader(const std::string& path) {
        if (path.empty() || path.find('/') != std::string::npos || path.find('\\') != std::string::npos) {
            return false;
        }
        if (path.find('.') != std::string::npos) return false;
        static const char* kNames[] = {
            "cstring", "cstdio", "cstdlib", "cmath", "ctime", "cstdint", "cstddef",
            "cctype", "cerrno", "climits", "cfloat", "csignal", "csetjmp", "cstdarg",
            "cstdbool", "cwchar", "cwctype", "cuchar", "cassert", "cinttypes",
            "iostream", "iomanip", "fstream", "sstream", "string", "string_view",
            "vector", "array", "deque", "list", "map", "set", "unordered_map",
            "unordered_set", "queue", "stack", "algorithm", "functional", "memory",
            "utility", "optional", "variant", "any", "tuple", "iterator", "numeric",
            "limits", "type_traits", "chrono", "thread", "mutex", "atomic", "future",
            "filesystem", "regex", "complex", "bitset", "stdexcept", "exception",
            "new", "typeinfo", "locale", "span", "ranges", "format", "concepts",
            "compare", "numbers", "bit", "initializer_list",
            nullptr
        };
        for (int i = 0; kNames[i]; i++) {
            if (path == kNames[i]) return true;
        }
        return false;
    }

    static bool astHasMemberAccess(const AstNode& e) {
        if (e.type == AstNode::Type::ExprMember) return true;
        for (const AstNode& c : e.children) {
            if (astHasMemberAccess(c)) return true;
        }
        return false;
    }

    // Slot[int] or Pair[int, string]. A '[' that starts with a number is a fixed
    // array (let buf: Point[8]), so this is only called when the next token is a type.
    std::string parseTypeArgs() {
        if (!match(TokenType::LBracket)) {
            throw std::runtime_error("Expected '[' at line " + std::to_string(peek().line));
        }
        if (peek().type == TokenType::RBracket) {
            throw std::runtime_error("Expected a type name at line " + std::to_string(peek().line));
        }
        std::string s = "[";
        for (;;) {
            s += parseTypeName();
            if (match(TokenType::Comma) && peek().type != TokenType::RBracket) {
                s += ",";
                continue;
            }
            break;
        }
        if (!match(TokenType::RBracket)) {
            throw std::runtime_error("Expected ']' after the type name at line " + std::to_string(peek().line));
        }
        s += "]";
        return s;
    }

    // struct:Name, or struct:Name[T, U] when the name is given types.
    std::string structTypeWithArgs(const std::string& name) {
        if (peek().type == TokenType::LBracket && pos_ + 1 < tokens_.size() &&
            tokens_[pos_ + 1].type != TokenType::Number) {
            return "struct:" + name + parseTypeArgs();
        }
        return "struct:" + name;
    }

    // enum:Name, or enum:Name[T] when the name is given types.
    std::string enumTypeWithArgs(const std::string& name) {
        if (peek().type == TokenType::LBracket && pos_ + 1 < tokens_.size() &&
            tokens_[pos_ + 1].type != TokenType::Number) {
            return "enum:" + name + parseTypeArgs();
        }
        return "enum:" + name;
    }

    static std::string typeAppBase(const std::string& name) { return nexaTypeAppBase(name); }

    std::string parseTypeName() {
        // Pointer types: *int, **char, *Point, etc. (prefix *, like Go / systems style)
        if (match(TokenType::Star)) {
            return std::string("*") + parseTypeName();
        }
        // Growable slice: []T, [][]int, []*Point
        if (match(TokenType::LBracket)) {
            if (!match(TokenType::RBracket)) {
                throw std::runtime_error("Expected ']' in []T at line " + std::to_string(peek().line));
            }
            return "[]" + parseTypeName();
        }
        // A tuple: (int, string) is struct __tup2[int,string].
        if (peek().type == TokenType::LParen) {
            const size_t line = peek().line;
            advance();
            std::vector<std::string> parts;
            if (peek().type != TokenType::RParen) {
                for (;;) {
                    parts.push_back(parseTypeName());
                    if (!match(TokenType::Comma) || peek().type == TokenType::RParen) break;
                }
            }
            if (!match(TokenType::RParen)) {
                throw std::runtime_error("Expected ')' after the tuple's types at line " + std::to_string(peek().line));
            }
            if (parts.size() < 2) {
                throw std::runtime_error("A tuple has two or more parts, like (int, string) at line " + std::to_string(line));
            }
            std::string s = "struct:" + tupleStructName(parts.size()) + "[";
            for (size_t i = 0; i < parts.size(); i++) s += (i ? "," : "") + parts[i];
            return s + "]";
        }
        if (match(TokenType::Enum)) {
            const Token& t = peek();
            if (t.type != TokenType::Identifier) {
                throw std::runtime_error("Expected enum name at line " + std::to_string(t.line));
            }
            advance();
            return enumTypeWithArgs(t.value);
        }
        if (match(TokenType::Fn)) {
            if (!match(TokenType::LParen)) {
                throw std::runtime_error("Expected '(' after fn in type at line " + std::to_string(peek().line));
            }
            std::vector<std::string> params;
            if (peek().type != TokenType::RParen) {
                for (;;) {
                    params.push_back(parseTypeName());
                    if (!match(TokenType::Comma)) break;
                }
            }
            if (!match(TokenType::RParen)) {
                throw std::runtime_error("Expected ')' in fn(...) type at line " + std::to_string(peek().line));
            }
            if (!match(TokenType::Colon)) {
                throw std::runtime_error("Expected ': Ret' after fn(...) type at line " + std::to_string(peek().line));
            }
            std::string ret = parseTypeName();
            return nexaMakeFnType(params, ret);
        }
        const Token& t = peek();
        if (t.type == TokenType::Identifier && t.value == "unsigned") {
            advance();
            const Token& t2 = peek();
            if (t2.type != TokenType::Identifier) {
                throw std::runtime_error("Expected 'char', 'int', 'short', or 'long' after 'unsigned' at line " + std::to_string(t2.line));
            }
            if (t2.value == "char") {
                advance();
                return "unsigned char";
            }
            if (t2.value == "int") {
                advance();
                return "unsigned int";
            }
            if (t2.value == "short") {
                advance();
                return "unsigned short";
            }
            if (t2.value == "long") {
                advance();
                return "unsigned long";
            }
            throw std::runtime_error("Expected 'char', 'int', 'short', or 'long' after 'unsigned' at line " + std::to_string(t2.line));
        }
        if (t.type != TokenType::Identifier) {
            throw std::runtime_error("Expected type name at line " + std::to_string(t.line));
        }
        std::string v = t.value;
        advance();
        if (peek().type == TokenType::ColonColon) {
            while (match(TokenType::ColonColon)) {
                const Token& part = peek();
                if (part.type != TokenType::Identifier) {
                    throw std::runtime_error("Expected name after '::' in type at line " + std::to_string(part.line));
                }
                v += "::";
                v += part.value;
                advance();
            }
            return "cpp:" + v;
        }
        if (isFilePrefix(v) && peek().type == TokenType::Dot) {
            advance();
            const Token& part = peek();
            if (part.type != TokenType::Identifier) {
                throw std::runtime_error("Expected a name after '" + v + ".' at line " + std::to_string(part.line));
            }
            advance();
            std::string q = v + "." + part.value;
            if (genericTypeAliases_.count(q)) return expandGenericAliasAt(q, t.line);
            if (typeAliases_.count(q)) {
                if (peek().type == TokenType::LBracket && pos_ + 1 < tokens_.size() &&
                    tokens_[pos_ + 1].type != TokenType::Number) {
                    throw std::runtime_error("'" + q + "' is a name for a type; it does not take [...] at line " +
                        std::to_string(peek().line));
                }
                return typeAliases_.at(q);
            }
            if (shapeNames_.count(q)) return "shape:" + q;
            if (enumNames_.count(q)) return enumTypeWithArgs(q);
            return structTypeWithArgs(q);
        }
        if (v == "map") {
            if (!match(TokenType::LBracket)) {
                throw std::runtime_error("Expected '[' after map at line " + std::to_string(peek().line));
            }
            std::string key = parseTypeName();
            if (!match(TokenType::RBracket)) {
                throw std::runtime_error("Expected ']' after map key type at line " + std::to_string(peek().line));
            }
            std::string val = parseTypeName();
            return "map[" + key + "]" + val;
        }
        if (v == "Result" || v == "result") {
            if (!match(TokenType::LBracket)) {
                throw std::runtime_error("Expected '[' after Result at line " + std::to_string(peek().line));
            }
            std::string inner = parseTypeName();
            if (!match(TokenType::RBracket)) {
                throw std::runtime_error("Expected ']' after Result inner type at line " + std::to_string(peek().line));
            }
            return nexaMakeResultType(inner);
        }
        if (v == "int") return "int";
        if (v == "short") return "short";
        if (v == "long") return "long";
        if (v == "size_t") return "size_t";
        if (v == "string") return "string";
        if (v == "bool") return "bool";
        if (v == "float" || v == "float64") return "float";
        if (v == "float32") return "float32";
        if (v == "char") return "char";
        if (v == "void") return "void";
        if (v == "Json" || v == "json") {
            if (!modules_.hasJson()) {
                throw std::runtime_error("Json requires #include <std/json>");
            }
            return "json";
        }
        if (genericTypeAliases_.count(v)) return expandGenericAliasAt(v, t.line);
        if (typeAliases_.count(v)) {
            if (peek().type == TokenType::LBracket && pos_ + 1 < tokens_.size() &&
                tokens_[pos_ + 1].type != TokenType::Number) {
                throw std::runtime_error("'" + v + "' is a name for a type; it does not take [...] at line " +
                    std::to_string(peek().line));
            }
            return typeAliases_.at(v);
        }
        if (shapeNames_.count(v)) return "shape:" + v;
        if (enumNames_.count(v)) return enumTypeWithArgs(v);
        if (typeParamScope_.count(v)) return "typevar:" + v;
        if (!definingAlias_.empty() && v == definingAlias_) {
            throw std::runtime_error("'" + v + "' names itself at line " + std::to_string(t.line));
        }
        return structTypeWithArgs(v);
    }

    void noteEnumPayload(const AstNode& n) {
        for (const AstNode& c : n.children) {
            if (c.type != AstNode::Type::EnumVariant || c.paramNames.empty()) continue;
            auto& fields = enumFields_[n.value][c.value];
            fields.clear();
            for (size_t i = 0; i < c.paramNames.size(); i++) {
                std::string ty = (i < c.paramTypes.size() && !c.paramTypes[i].empty()) ? c.paramTypes[i] : "int";
                fields.push_back({c.paramNames[i], std::move(ty)});
            }
        }
    }

    void noteStructFields(const AstNode& n) {
        if (n.type != AstNode::Type::StructDef) return;
        structNames_.insert(n.value);
        std::set<std::string>& fields = structFieldNames_[n.value];
        for (const std::string& f : n.paramNames) fields.insert(f);
        if (!n.typeParams.empty()) structTypeParams_[n.value] = n.typeParams;
    }

    // Struct types a module brings with it. HttpResponse, HttpServer and
    // HttpRequest are std/http's, and are named here so `let r: HttpResponse`
    // and `r.value().status` type the same way a user struct does;
    // Transpiler.hpp maps them onto the runtime's structs and so never emits a
    // definition for any of them.
    void noteModuleTypes() {
        if (!modules_.hasHttp()) return;
        noteModuleStruct("HttpResponse", { "status", "body", "headers" });
        noteModuleStruct("HttpServer", { "port", "socket" });
        noteModuleStruct("HttpRequest", { "method", "path", "body", "headers", "socket" });
    }

    void noteModuleStruct(const std::string& name, const std::vector<std::string>& fieldNames) {
        if (structNames_.count(name)) return;
        structNames_.insert(name);
        std::set<std::string>& fields = structFieldNames_[name];
        for (const std::string& f : fieldNames) fields.insert(f);
    }

    void noteTypeDefs(const std::vector<AstNode>& nodes) {
        for (const AstNode& n : nodes) {
            // A priv type is still noted so the parent can parse lib.Box { ... }
            // and then reject it; a priv alias is not expanded for the parent.
            if (n.type == AstNode::Type::StructDef) noteStructFields(n);
            else if (n.type == AstNode::Type::EnumDef) {
                enumNames_.insert(n.value);
                noteEnumPayload(n);
                if (!n.typeParams.empty()) enumTypeParams_[n.value] = n.typeParams;
            }
            else if (n.type == AstNode::Type::ShapeDef) shapeNames_.insert(n.value);
            else if (n.type == AstNode::Type::TypeAlias && !n.isPrivate) {
                if (n.typeParams.empty()) typeAliases_[n.value] = n.declType;
                else genericTypeAliases_[n.value] = GenericTypeAlias{n.typeParams, n.declType};
            }
        }
    }

    // priv fn / priv struct / priv enum / priv type / priv shape / priv let
    bool looksLikePrivDecl() const {
        if (peek().type != TokenType::Identifier || peek().value != "priv") return false;
        if (pos_ + 1 >= tokens_.size()) return false;
        const Token& n = tokens_[pos_ + 1];
        if (n.type == TokenType::Fn || n.type == TokenType::Struct || n.type == TokenType::Enum ||
            n.type == TokenType::Let) {
            return true;
        }
        if (n.type == TokenType::Identifier && n.value == "type" &&
            pos_ + 3 < tokens_.size() &&
            tokens_[pos_ + 2].type == TokenType::Identifier &&
            (tokens_[pos_ + 3].type == TokenType::Assign ||
             tokens_[pos_ + 3].type == TokenType::LBracket)) {
            return true;
        }
        if (n.type == TokenType::Identifier && n.value == "shape" &&
            pos_ + 3 < tokens_.size() &&
            tokens_[pos_ + 2].type == TokenType::Identifier &&
            tokens_[pos_ + 3].type == TokenType::LBrace) {
            return true;
        }
        return false;
    }

    AstNode parsePrivDecl() {
        size_t line = peek().line;
        if (peek().type != TokenType::Identifier || peek().value != "priv") {
            throw std::runtime_error("Expected 'priv' at line " + std::to_string(line));
        }
        advance();
        AstNode node;
        const Token& n = peek();
        if (n.type == TokenType::Fn) {
            if (pos_ + 1 < tokens_.size() && tokens_[pos_ + 1].type == TokenType::Main) {
                throw std::runtime_error("fn main cannot be priv at line " + std::to_string(line));
            }
            node = parseFunction();
        } else if (n.type == TokenType::Struct) {
            node = parseStruct();
        } else if (n.type == TokenType::Enum) {
            node = parseEnum();
        } else if (n.type == TokenType::Let) {
            node = parseVariable();
        } else if (n.type == TokenType::Identifier && n.value == "type") {
            node = parseTypeAlias();
        } else if (n.type == TokenType::Identifier && n.value == "shape") {
            node = parseShape();
        } else {
            throw std::runtime_error("Expected a declaration after priv at line " + std::to_string(peek().line));
        }
        if (node.isExtern) {
            throw std::runtime_error("extern fn cannot be priv at line " + std::to_string(line));
        }
        node.isPrivate = true;
        return node;
    }

    bool looksLikeTypeAt(size_t p) const {
        if (p >= tokens_.size()) return false;
        const Token& t = tokens_[p];
        if (t.type == TokenType::Star) return looksLikeTypeAt(p + 1);
        if (t.type == TokenType::LBracket) {
            if (p + 1 < tokens_.size() && tokens_[p + 1].type == TokenType::RBracket) {
                return looksLikeTypeAt(p + 2);
            }
            return false;
        }
        if (t.type == TokenType::Enum) return true;
        if (t.type == TokenType::Fn) return true;
        if (t.type != TokenType::Identifier) return false;
        if (p + 1 < tokens_.size() && tokens_[p + 1].type == TokenType::ColonColon) return true;
        if (isFilePrefix(t.value) && p + 2 < tokens_.size() &&
            tokens_[p + 1].type == TokenType::Dot && tokens_[p + 2].type == TokenType::Identifier) {
            return true;
        }
        const std::string& v = t.value;
        if (v == "int" || v == "short" || v == "long" || v == "size_t" ||
            v == "float" || v == "float64" || v == "float32" || v == "char" || v == "bool" || v == "string" ||
            v == "void" || v == "unsigned" || v == "map" || v == "Json" || v == "json" ||
            v == "Result" || v == "result") {
            return true;
        }
        return structNames_.count(v) != 0 || enumNames_.count(v) != 0 || shapeNames_.count(v) != 0 ||
               typeAliases_.count(v) != 0 || genericTypeAliases_.count(v) != 0 ||
               typeParamScope_.count(v) != 0;
    }

    bool looksLikeType() const {
        return looksLikeTypeAt(pos_);
    }

    AstNode parseSizeof() {
        size_t line = peek().line;
        if (!match(TokenType::Sizeof)) {
            throw std::runtime_error("Expected 'sizeof' at line " + std::to_string(line));
        }
        if (match(TokenType::LParen)) {
            if (looksLikeType()) {
                std::string ty = parseTypeName();
                if (ty == "void") {
                    throw std::runtime_error("sizeof(void) is not allowed at line " + std::to_string(line));
                }
                if (!match(TokenType::RParen)) {
                    throw std::runtime_error("Expected ')' after sizeof type at line " + std::to_string(peek().line));
                }
                return {AstNode::Type::ExprSizeof, ty, {}};
            }
            AstNode inner = parseExpression();
            if (!match(TokenType::RParen)) {
                throw std::runtime_error("Expected ')' after sizeof(...) at line " + std::to_string(peek().line));
            }
            return {AstNode::Type::ExprSizeof, "", {std::move(inner)}};
        }
        return {AstNode::Type::ExprSizeof, "", {parseUnary()}};
    }

    static bool isAllocatableType(const std::string& ty) {
        if (ty.empty() || ty == "void") return false;
        return true;
    }

    AstNode parseNewExpr() {
        size_t line = peek().line;
        if (!match(TokenType::New)) {
            throw std::runtime_error("Expected 'new' at line " + std::to_string(line));
        }
        std::string ty = parseTypeName();
        if (!isAllocatableType(ty)) {
            throw std::runtime_error("Cannot allocate type '" + ty + "' at line " + std::to_string(line));
        }
        AstNode node{AstNode::Type::ExprNew, ty, {}};
        if (match(TokenType::LBracket)) {
            node.children.push_back(parseExpression());
            if (!match(TokenType::RBracket)) {
                throw std::runtime_error("Expected ']' after new T[...] at line " + std::to_string(peek().line));
            }
            node.isFixedArray = true;
        }
        return node;
    }

    AstNode parseDeleteStmt() {
        size_t line = peek().line;
        if (!match(TokenType::Delete)) {
            throw std::runtime_error("Expected 'delete' at line " + std::to_string(line));
        }
        bool isArray = false;
        if (match(TokenType::LBracket)) {
            if (!match(TokenType::RBracket)) {
                throw std::runtime_error("Expected ']' after 'delete[' at line " + std::to_string(peek().line));
            }
            isArray = true;
        }
        AstNode expr = parseExpression();
        if (!match(TokenType::Semicolon)) {
            throw std::runtime_error("Expected ';' after delete at line " + std::to_string(peek().line));
        }
        return {AstNode::Type::StmtDelete, isArray ? "[]" : "", {std::move(expr)}};
    }

    // shape Drawable { fn draw(); fn width(): int; }
    // The functions are named here and written on the struct. A shape is not
    // a value, so this is only a parameter type.
    AstNode parseShape() {
        size_t line = peek().line;
        if (peek().type != TokenType::Identifier || peek().value != "shape") {
            throw std::runtime_error("Expected 'shape' at line " + std::to_string(line));
        }
        advance();
        const Token& nameTok = peek();
        if (nameTok.type != TokenType::Identifier) {
            throw std::runtime_error("Expected shape name at line " + std::to_string(nameTok.line));
        }
        advance();
        std::string sname = nameTok.value;
        if (sname == "main") {
            throw std::runtime_error("Invalid shape name 'main' at line " + std::to_string(line));
        }
        if (structNames_.count(sname) || enumNames_.count(sname) || shapeNames_.count(sname) ||
            typeAliases_.count(sname) || genericTypeAliases_.count(sname)) {
            throw std::runtime_error("Duplicate type name '" + sname + "' at line " + std::to_string(line));
        }
        shapeNames_.insert(sname);
        if (!match(TokenType::LBrace)) {
            throw std::runtime_error("Expected '{' at line " + std::to_string(peek().line));
        }
        AstNode node{AstNode::Type::ShapeDef, sname, {}};
        node.line = line;
        std::set<std::string> seen;
        while (peek().type != TokenType::RBrace) {
            if (peek().type == TokenType::Eof) {
                throw std::runtime_error("Unclosed shape body starting at line " + std::to_string(line));
            }
            if (peek().type != TokenType::Fn) {
                throw std::runtime_error("a shape names functions; write fn " + peek().value +
                    "(); at line " + std::to_string(peek().line));
            }
            AstNode sig = parseShapeSignature();
            if (!seen.insert(sig.value).second) {
                throw std::runtime_error("Duplicate function '" + sig.value + "' in shape '" + sname +
                    "' at line " + std::to_string(sig.line));
            }
            node.children.push_back(std::move(sig));
        }
        if (!match(TokenType::RBrace)) {
            throw std::runtime_error("Expected '}' at end of shape at line " + std::to_string(peek().line));
        }
        match(TokenType::Semicolon);
        return node;
    }

    // `fn draw(n: int): void;` — the name and the types, and no body.
    AstNode parseShapeSignature() {
        size_t line = peek().line;
        if (!match(TokenType::Fn)) {
            throw std::runtime_error("Expected 'fn' at line " + std::to_string(line));
        }
        const Token& nameTok = peek();
        if (nameTok.type != TokenType::Identifier) {
            throw std::runtime_error("Expected function name at line " + std::to_string(nameTok.line));
        }
        advance();
        std::string name = nameTok.value;
        if (name == "self") {
            throw std::runtime_error("Invalid function name 'self' at line " + std::to_string(line));
        }
        if (!match(TokenType::LParen)) {
            throw std::runtime_error("Expected '(' at line " + std::to_string(peek().line));
        }
        std::vector<std::string> params;
        std::vector<std::string> types;
        std::vector<bool> hasDefault;
        std::vector<AstNode> defaults;
        if (peek().type != TokenType::RParen) {
            for (;;) {
                const Token& p = peek();
                if (p.type != TokenType::Identifier) {
                    throw std::runtime_error("Expected parameter name at line " + std::to_string(p.line));
                }
                params.push_back(p.value);
                advance();
                std::string ptype = "int";
                if (match(TokenType::Colon)) {
                    ptype = parseTypeName();
                }
                types.push_back(ptype);
                if (peek().type == TokenType::Assign) {
                    throw std::runtime_error("a shape function has no default at line " + std::to_string(p.line));
                }
                hasDefault.push_back(false);
                defaults.push_back(AstNode{AstNode::Type::ExprIntLiteral, "0", {}});
                if (!match(TokenType::Comma) || peek().type == TokenType::RParen) break;
            }
        }
        if (!match(TokenType::RParen)) {
            throw std::runtime_error("Expected ')' at line " + std::to_string(peek().line));
        }
        std::string fnReturnType;
        if (match(TokenType::Colon)) {
            fnReturnType = parseTypeName();
        }
        if (peek().type == TokenType::LBrace) {
            throw std::runtime_error("a shape names the function; the struct writes it, at line " +
                std::to_string(peek().line));
        }
        if (!match(TokenType::Semicolon)) {
            throw std::runtime_error("Expected ';' after the function at line " + std::to_string(peek().line));
        }
        AstNode sig{AstNode::Type::Function, name, {}};
        sig.line = line;
        sig.fnReturnType = std::move(fnReturnType);
        sig.paramNames = std::move(params);
        sig.paramTypes = std::move(types);
        sig.paramHasDefault = std::move(hasDefault);
        sig.paramDefaults = std::move(defaults);
        return sig;
    }

    AstNode parseStruct() {
        size_t line = peek().line;
        if (!match(TokenType::Struct)) {
            throw std::runtime_error("Expected 'struct' at line " + std::to_string(line));
        }
        const Token& nameTok = peek();
        if (nameTok.type != TokenType::Identifier) {
            throw std::runtime_error("Expected struct name at line " + std::to_string(nameTok.line));
        }
        advance();
        std::string sname = nameTok.value;
        if (sname == "main") {
            throw std::runtime_error("Invalid struct name 'main' at line " + std::to_string(line));
        }
        if (shapeNames_.count(sname) || typeAliases_.count(sname) || genericTypeAliases_.count(sname)) {
            throw std::runtime_error("Duplicate type name '" + sname + "' at line " + std::to_string(line));
        }
        structNames_.insert(sname);
        structFieldNames_[sname];
        std::vector<std::string> typeParams;
        if (peek().type == TokenType::LBracket) {
            typeParams = parseTypeParams(line);
            structTypeParams_[sname] = typeParams;
        }
        if (!match(TokenType::LBrace)) {
            throw std::runtime_error("Expected '{' at line " + std::to_string(peek().line));
        }
        AstNode node{AstNode::Type::StructDef, sname, {}};
        while (peek().type != TokenType::RBrace) {
            if (peek().type == TokenType::Eof) {
                throw std::runtime_error("Unclosed struct body starting at line " + std::to_string(line));
            }
            // priv fn / priv field: only before a method or a field name:type.
            // A field named priv is still `priv: int` (colon right after).
            bool memberPriv = false;
            if (peek().type == TokenType::Identifier && peek().value == "priv" &&
                pos_ + 1 < tokens_.size()) {
                const Token& n = tokens_[pos_ + 1];
                if (n.type == TokenType::Fn ||
                    (n.type == TokenType::Identifier && pos_ + 2 < tokens_.size() &&
                     tokens_[pos_ + 2].type == TokenType::Colon)) {
                    advance();
                    memberPriv = true;
                }
            }
            if (peek().type == TokenType::Fn) {
                // A method that names a type temporarily replaces the struct's
                // type names; put them back so a later field can still use T.
                std::set<std::string> savedTypeParams = typeParamScope_;
                AstNode meth = parseFunction();
                typeParamScope_ = std::move(savedTypeParams);
                if (meth.value == "self") {
                    throw std::runtime_error("Invalid method name 'self' at line " + std::to_string(line));
                }
                for (const std::string& f : node.paramNames) {
                    if (f == meth.value) {
                        throw std::runtime_error("Method '" + meth.value + "' collides with field '" + f +
                            "' at line " + std::to_string(line));
                    }
                }
                meth.receiverType = "struct:" + sname;
                meth.isPrivate = memberPriv;
                node.children.push_back(std::move(meth));
                continue;
            }
            const Token& fieldTok = peek();
            if (fieldTok.type != TokenType::Identifier) {
                throw std::runtime_error("Expected field name or method at line " + std::to_string(fieldTok.line));
            }
            if (fieldTok.value == "self") {
                throw std::runtime_error("Invalid field name 'self' at line " + std::to_string(fieldTok.line));
            }
            advance();
            node.paramNames.push_back(fieldTok.value);
            node.paramIsPrivate.push_back(memberPriv);
            structFieldNames_[sname].insert(fieldTok.value);
            if (!match(TokenType::Colon)) {
                throw std::runtime_error("Expected ':' after field name at line " + std::to_string(peek().line));
            }
            node.paramTypes.push_back(parseTypeName());
            // A field may carry a default: `count: int = 0;`. It fills in when a
            // struct literal omits the field and when a value is declared with no
            // literal at all (`let p: Point;`).
            if (match(TokenType::Assign)) {
                node.paramHasDefault.push_back(true);
                node.paramDefaults.push_back(parseValueExpr());
            } else {
                node.paramHasDefault.push_back(false);
                node.paramDefaults.push_back(AstNode{AstNode::Type::ExprIntLiteral, "0", {}});
            }
            if (!match(TokenType::Semicolon)) {
                throw std::runtime_error("Expected ';' after struct field at line " + std::to_string(peek().line));
            }
        }
        if (!match(TokenType::RBrace)) {
            throw std::runtime_error("Expected '}' at end of struct at line " + std::to_string(peek().line));
        }
        node.typeParams = std::move(typeParams);
        if (!node.typeParams.empty()) typeParamScope_.clear();
        match(TokenType::Semicolon);
        return node;
    }

    AstNode parseEnum() {
        size_t line = peek().line;
        if (!match(TokenType::Enum)) {
            throw std::runtime_error("Expected 'enum' at line " + std::to_string(line));
        }
        const Token& nameTok = peek();
        if (nameTok.type != TokenType::Identifier) {
            throw std::runtime_error("Expected enum name at line " + std::to_string(nameTok.line));
        }
        advance();
        std::string ename = nameTok.value;
        if (ename == "main") {
            throw std::runtime_error("Invalid enum name 'main' at line " + std::to_string(line));
        }
        if (shapeNames_.count(ename) || typeAliases_.count(ename) || genericTypeAliases_.count(ename)) {
            throw std::runtime_error("Duplicate type name '" + ename + "' at line " + std::to_string(line));
        }
        enumNames_.insert(ename);
        std::vector<std::string> typeParams;
        if (peek().type == TokenType::LBracket) {
            typeParams = parseTypeParams(line);
            enumTypeParams_[ename] = typeParams;
        }
        if (!match(TokenType::LBrace)) {
            throw std::runtime_error("Expected '{' at line " + std::to_string(peek().line));
        }
        AstNode node{AstNode::Type::EnumDef, ename, {}};
        std::set<std::string> seenVariant;
        while (peek().type != TokenType::RBrace) {
            if (peek().type == TokenType::Eof) {
                throw std::runtime_error("Unclosed enum body starting at line " + std::to_string(line));
            }
            const Token& vTok = peek();
            if (vTok.type != TokenType::Identifier) {
                throw std::runtime_error("Expected variant name at line " + std::to_string(vTok.line));
            }
            advance();
            if (!seenVariant.insert(vTok.value).second) {
                throw std::runtime_error("Duplicate variant '" + vTok.value + "' at line " + std::to_string(vTok.line));
            }
            node.paramNames.push_back(vTok.value);
            if (peek().type == TokenType::LBrace) {
                advance();
                AstNode var{AstNode::Type::EnumVariant, vTok.value, {}};
                var.line = vTok.line;
                var.srcFile = currentFilePath_;
                std::set<std::string> seenField;
                while (peek().type != TokenType::RBrace) {
                    if (peek().type == TokenType::Eof) {
                        throw std::runtime_error("Unclosed variant '" + vTok.value + "' at line " + std::to_string(vTok.line));
                    }
                    const Token& ftok = peek();
                    if (ftok.type != TokenType::Identifier) {
                        throw std::runtime_error("Expected a field name in " + vTok.value + " at line " + std::to_string(ftok.line));
                    }
                    if (!seenField.insert(ftok.value).second) {
                        throw std::runtime_error("Duplicate field '" + ftok.value + "' in " + vTok.value + " at line " +
                            std::to_string(ftok.line));
                    }
                    advance();
                    if (!match(TokenType::Colon)) {
                        throw std::runtime_error("Expected ':' after '" + ftok.value + "' at line " + std::to_string(peek().line));
                    }
                    std::string fty = parseTypeName();
                    if (fty == "void") {
                        throw std::runtime_error("A field cannot be void at line " + std::to_string(ftok.line));
                    }
                    var.paramNames.push_back(ftok.value);
                    var.paramTypes.push_back(std::move(fty));
                    if (!match(TokenType::Semicolon)) {
                        throw std::runtime_error("Expected ';' after the field at line " + std::to_string(peek().line));
                    }
                }
                if (!match(TokenType::RBrace)) {
                    throw std::runtime_error("Expected '}' after " + vTok.value + " at line " + std::to_string(peek().line));
                }
                if (!var.paramNames.empty()) node.children.push_back(std::move(var));
            }
            if (!match(TokenType::Semicolon)) {
                throw std::runtime_error("Expected ';' after enum variant at line " + std::to_string(peek().line));
            }
        }
        noteEnumPayload(node);
        if (node.paramNames.empty()) {
            throw std::runtime_error("Enum must have at least one variant at line " + std::to_string(line));
        }
        if (!match(TokenType::RBrace)) {
            throw std::runtime_error("Expected '}' at end of enum at line " + std::to_string(peek().line));
        }
        node.typeParams = std::move(typeParams);
        if (!node.typeParams.empty()) typeParamScope_.clear();
        match(TokenType::Semicolon);
        return node;
    }

    // Replace typevar:P in an alias body with the type given for P.
    static std::string substAliasTypeVars(std::string body,
                                          const std::vector<std::string>& params,
                                          const std::vector<std::string>& args) {
        for (size_t i = 0; i < params.size() && i < args.size(); i++) {
            const std::string from = "typevar:" + params[i];
            size_t p = 0;
            while ((p = body.find(from, p)) != std::string::npos) {
                const size_t e = p + from.size();
                if (e < body.size() && (std::isalnum((unsigned char)body[e]) || body[e] == '_')) {
                    p = e;
                    continue;
                }
                body.replace(p, from.size(), args[i]);
                p += args[i].size();
            }
        }
        return body;
    }

    std::vector<std::string> parseTypeArgList(size_t line) {
        if (!match(TokenType::LBracket)) {
            throw std::runtime_error("Expected '[' at line " + std::to_string(line));
        }
        if (peek().type == TokenType::RBracket) {
            throw std::runtime_error("Expected a type name at line " + std::to_string(peek().line));
        }
        std::vector<std::string> args;
        for (;;) {
            args.push_back(parseTypeName());
            if (!match(TokenType::Comma) || peek().type == TokenType::RBracket) break;
        }
        if (!match(TokenType::RBracket)) {
            throw std::runtime_error("Expected ']' after the type name at line " + std::to_string(peek().line));
        }
        return args;
    }

    std::string expandGenericAliasAt(const std::string& name, size_t line) {
        auto it = genericTypeAliases_.find(name);
        if (it == genericTypeAliases_.end()) {
            throw std::runtime_error("'" + name + "' is not a type at line " + std::to_string(line));
        }
        const GenericTypeAlias& g = it->second;
        if (peek().type != TokenType::LBracket || pos_ + 1 >= tokens_.size() ||
            tokens_[pos_ + 1].type == TokenType::Number) {
            throw std::runtime_error("'" + name + "' names " + std::to_string(g.typeParams.size()) +
                (g.typeParams.size() == 1 ? " type" : " types") + "; write " + name + "[...] at line " +
                std::to_string(line));
        }
        std::vector<std::string> args = parseTypeArgList(line);
        if (args.size() != g.typeParams.size()) {
            throw std::runtime_error("'" + name + "' names " + std::to_string(g.typeParams.size()) +
                (g.typeParams.size() == 1 ? " type" : " types") + " at line " + std::to_string(line));
        }
        return substAliasTypeVars(g.body, g.typeParams, args);
    }

    // type Id = int; type Dict[T] = map[string]T. The name is expanded here, so
    // a program that never writes type is unchanged later.
    AstNode parseTypeAlias() {
        size_t line = peek().line;
        if (peek().type != TokenType::Identifier || peek().value != "type") {
            throw std::runtime_error("Expected 'type' at line " + std::to_string(line));
        }
        advance();
        const Token& nameTok = peek();
        if (nameTok.type != TokenType::Identifier) {
            throw std::runtime_error("Expected a name after type at line " + std::to_string(nameTok.line));
        }
        const std::string name = nameTok.value;
        advance();
        if (name == "main") {
            throw std::runtime_error("Invalid type name 'main' at line " + std::to_string(line));
        }
        if (isBuiltinTypeName(name) || name == "float64") {
            throw std::runtime_error("'" + name + "' is already a type at line " + std::to_string(line));
        }
        if (structNames_.count(name) || enumNames_.count(name) || shapeNames_.count(name) ||
            typeAliases_.count(name) || genericTypeAliases_.count(name)) {
            throw std::runtime_error("Duplicate type name '" + name + "' at line " + std::to_string(line));
        }
        std::vector<std::string> typeParams;
        if (peek().type == TokenType::LBracket) {
            typeParams = parseTypeParams(line);
        }
        if (!match(TokenType::Assign)) {
            throw std::runtime_error("Expected '=' after the type name at line " + std::to_string(peek().line));
        }
        definingAlias_ = name;
        std::string ty;
        try {
            ty = parseTypeName();
        } catch (...) {
            definingAlias_.clear();
            if (!typeParams.empty()) typeParamScope_.clear();
            throw;
        }
        definingAlias_.clear();
        if (!typeParams.empty()) typeParamScope_.clear();
        if (ty == "void") {
            throw std::runtime_error("a type name cannot be void at line " + std::to_string(line));
        }
        if (!match(TokenType::Semicolon)) {
            throw std::runtime_error("Expected ';' after the type at line " + std::to_string(peek().line));
        }
        if (typeParams.empty()) {
            typeAliases_[name] = ty;
        } else {
            genericTypeAliases_[name] = GenericTypeAlias{typeParams, ty};
        }
        AstNode node{AstNode::Type::TypeAlias, name, {}};
        node.declType = std::move(ty);
        node.typeParams = std::move(typeParams);
        node.line = line;
        node.srcFile = currentFilePath_;
        return node;
    }

    // ident.method(...) or ident.field.method(...) as a statement (result discarded).
    // Distinguished from member assignment (ident.field = ...).
    bool looksLikeIndexedDotCallStmt() const {
        if (pos_ + 3 >= tokens_.size()) return false;
        if (tokens_[pos_].type != TokenType::Identifier) return false;
        if (tokens_[pos_ + 1].type != TokenType::LBracket) return false;
        int depth = 0;
        for (size_t i = pos_ + 1; i < tokens_.size(); i++) {
            if (tokens_[i].type == TokenType::LBracket) depth++;
            else if (tokens_[i].type == TokenType::RBracket) {
                depth--;
                if (depth == 0) {
                    size_t j = i + 1;
                    while (j < tokens_.size() && tokens_[j].type == TokenType::LBracket) {
                        int d2 = 0;
                        size_t k = j;
                        for (; k < tokens_.size(); k++) {
                            if (tokens_[k].type == TokenType::LBracket) d2++;
                            else if (tokens_[k].type == TokenType::RBracket) {
                                d2--;
                                if (d2 == 0) {
                                    j = k + 1;
                                    break;
                                }
                            }
                        }
                        if (k >= tokens_.size()) return false;
                    }
                    if (j + 2 < tokens_.size() &&
                        (tokens_[j].type == TokenType::Dot || tokens_[j].type == TokenType::Arrow) &&
                        tokens_[j + 1].type == TokenType::Identifier &&
                        tokens_[j + 2].type == TokenType::LParen) {
                        return true;
                    }
                    return false;
                }
            }
        }
        return false;
    }

    bool looksLikeDotMethodCallStmt() const {
        if (pos_ + 1 >= tokens_.size()) return false;
        if (tokens_[pos_].type != TokenType::Identifier) return false;
        if (tokens_[pos_ + 1].type != TokenType::Dot && tokens_[pos_ + 1].type != TokenType::Arrow)
            return false;
        size_t i = pos_ + 1;
        while (i + 1 < tokens_.size() &&
               (tokens_[i].type == TokenType::Dot || tokens_[i].type == TokenType::Arrow)) {
            if (tokens_[i + 1].type != TokenType::Identifier) return false;
            i += 2;
            if (i < tokens_.size() && tokens_[i].type == TokenType::LParen) return true;
        }
        return false;
    }

    AstNode parseExprStatement() {
        AstNode expr = parseExpression();
        // An assignment to something that is not a plain name -- (*xs)[i] = v,
        // (*shop)[k] += 1, (*p).x = 2: the target was read as an expression.
        if (expr.type == AstNode::Type::ExprArrayIndex || expr.type == AstNode::Type::ExprMember ||
            expr.type == AstNode::Type::ExprDeref) {
            static const std::pair<TokenType, const char*> ops[] = {
                {TokenType::Assign, "="}, {TokenType::PlusAssign, "+="}, {TokenType::MinusAssign, "-="},
                {TokenType::StarAssign, "*="}, {TokenType::SlashAssign, "/="}, {TokenType::PercentAssign, "%="},
                {TokenType::BitAndAssign, "&="}, {TokenType::BitOrAssign, "|="}, {TokenType::BitXorAssign, "^="},
                {TokenType::ShlAssign, "<<="}, {TokenType::ShrAssign, ">>="},
                {TokenType::PlusPlus, "++"}, {TokenType::MinusMinus, "--"},
            };
            for (const auto& op : ops) {
                if (peek().type != op.first) continue;
                advance();
                std::string o = op.second;
                AstNode value = incDecOrValue(o);
                if (!match(TokenType::Semicolon)) {
                    throw std::runtime_error("Expected ';' at line " + std::to_string(peek().line));
                }
                AstNode assign{AstNode::Type::AssnMember, o, {}};
                assign.children.push_back(std::move(expr));
                assign.children.push_back(std::move(value));
                return assign;
            }
        }
        if (!match(TokenType::Semicolon)) {
            throw std::runtime_error("Expected ';' after expression at line " + std::to_string(peek().line));
        }
        return expr;
    }

    AstNode parseMemberAssignment() {
        const size_t start = pos_;
        size_t line = peek().line;
        const Token& nameTok = peek();
        if (nameTok.type != TokenType::Identifier) {
            throw std::runtime_error("Expected variable name at line " + std::to_string(line));
        }
        advance();
        AstNode cur{AstNode::Type::ExprVarRef, nameTok.value, {}};
        if (isFilePrefix(nameTok.value) && peek().type == TokenType::Dot) {
            advance();
            const Token& part = peek();
            if (part.type != TokenType::Identifier) {
                throw std::runtime_error("Expected a name after '" + nameTok.value + ".' at line " +
                                         std::to_string(part.line));
            }
            advance();
            cur.value = nameTok.value + "." + part.value;
        }
        while (peek().type == TokenType::Dot || peek().type == TokenType::Arrow) {
            bool arrow = peek().type == TokenType::Arrow;
            advance();
            const Token& ftok = peek();
            if (ftok.type != TokenType::Identifier) {
                throw std::runtime_error(std::string("Expected field name after '") + (arrow ? "->" : ".") +
                    "' at line " + std::to_string(ftok.line));
            }
            advance();
            AstNode mem{AstNode::Type::ExprMember, ftok.value, {std::move(cur)}};
            mem.isArrowMember = arrow;
            cur = std::move(mem);
        }
        // s.items[i] = v, b.cells[r][c]++, s.m[k].name = n: the target goes on
        // past the fields, so read all of it as an expression
        if (peek().type == TokenType::LBracket) {
            pos_ = start;
            return parseExprStatement();
        }
        if (cur.type != AstNode::Type::ExprMember) {
            if (cur.type == AstNode::Type::ExprVarRef && cur.value.find('.') != std::string::npos) {
                pos_ = start;
                return parseAssignment();
            }
            throw std::runtime_error("Expected member assignment (e.g. obj.field = ... or ptr->field = ...) at line " + std::to_string(line));
        }
        std::string op = "=";
        if (match(TokenType::Assign)) {
            op = "=";
        } else if (match(TokenType::PlusAssign)) {
            op = "+=";
        } else if (match(TokenType::MinusAssign)) {
            op = "-=";
        } else if (match(TokenType::StarAssign)) {
            op = "*=";
        } else if (match(TokenType::SlashAssign)) {
            op = "/=";
        } else if (match(TokenType::PercentAssign)) {
            op = "%=";
        } else if (match(TokenType::BitAndAssign)) {
            op = "&=";
        } else if (match(TokenType::BitOrAssign)) {
            op = "|=";
        } else if (match(TokenType::BitXorAssign)) {
            op = "^=";
        } else if (match(TokenType::ShlAssign)) {
            op = "<<=";
        } else if (match(TokenType::ShrAssign)) {
            op = ">>=";
        } else if (peek().type == TokenType::PlusPlus || peek().type == TokenType::MinusMinus) {
            op = peek().type == TokenType::PlusPlus ? "++" : "--";
            advance();
        } else {
            throw std::runtime_error("Expected '=' or compound assignment at line " + std::to_string(peek().line));
        }
        // p.x++ and xs[i]-- are += 1 and -= 1, as they are on a variable
        AstNode expr = incDecOrValue(op);
        if (!match(TokenType::Semicolon)) {
            throw std::runtime_error("Expected ';' at line " + std::to_string(peek().line));
        }
        AstNode node{AstNode::Type::AssnMember, op, {std::move(cur), std::move(expr)}};
        return node;
    }

    // The std modules Modules.hpp knows how to emit (SYNTAX/Modules.txt).
    static const std::vector<std::string>& knownStdModules() {
        static const std::vector<std::string> mods = {
            "std/io", "std/os", "std/file", "std/dll", "std/random", "std/math",
            "std/crypto", "std/network", "std/json", "std/time", "std/thread",
            "std/gfx", "std/gfx3d", "std/physics", "std/ui", "std/inline", "std/term",
        };
        return mods;
    }

    static bool isKnownStdModule(const std::string& path) {
        for (const std::string& m : knownStdModules()) {
            if (m == path) return true;
        }
        return false;
    }

    static std::string knownStdModuleList() {
        std::string out;
        for (const std::string& m : knownStdModules()) {
            if (!out.empty()) out += ", ";
            out += m;
        }
        return out;
    }

    static bool isNexaIdent(const std::string& s) {
        if (s.empty() || !(std::isalpha((unsigned char)s[0]) || s[0] == '_')) return false;
        for (unsigned char c : s) {
            if (!(std::isalnum(c) || c == '_')) return false;
        }
        return true;
    }

    // Names a file must not take: they are already how a std module is called.
    static bool isStdCallPrefix(const std::string& s) {
        static const std::set<std::string> p = {
            "io", "os", "file", "dll", "random", "math", "crypto", "http", "tcp", "udp", "upnp",
            "json", "time", "thread", "gfx", "gfx3d", "physics", "ui", "term",
        };
        return p.count(s) != 0;
    }

    static std::string trimEdge(std::string s) {
        size_t a = 0;
        while (a < s.size() && (s[a] == ' ' || s[a] == '\t' || s[a] == '\r')) a++;
        size_t b = s.size();
        while (b > a && (s[b - 1] == ' ' || s[b - 1] == '\t' || s[b - 1] == '\r')) b--;
        return s.substr(a, b - a);
    }

    // The name after `#include "f.nxa" as name`, or empty when the line stops at the path.
    std::string includeAlias(const std::string& raw, size_t endDelim, size_t line) {
        std::string rest = trimEdge(raw.substr(endDelim + 1));
        if (rest.empty()) return "";
        if (rest.size() < 3 || rest.compare(0, 3, "as ") != 0) {
            throw std::runtime_error("Expected 'as name' after the include path at line " + std::to_string(line));
        }
        std::string name = trimEdge(rest.substr(3));
        if (!isNexaIdent(name)) {
            throw std::runtime_error("'" + name + "' is not a name an included file can take at line " +
                                     std::to_string(line));
        }
        return name;
    }

    void claimFilePrefix(const std::string& prefix, const std::string& absPath, size_t line) {
        if (!isNexaIdent(prefix)) {
            throw std::runtime_error("'" + prefix +
                "' is not a name an included file can take; write #include \"...\" as name at line " +
                std::to_string(line));
        }
        if (isStdCallPrefix(prefix)) {
            throw std::runtime_error("'" + prefix +
                "' is already a module; write #include \"...\" as name at line " + std::to_string(line));
        }
        auto it = filePrefixes_->find(prefix);
        if (it != filePrefixes_->end() && it->second != absPath) {
            throw std::runtime_error("'" + prefix + "' already names " + it->second +
                "; include one of them as a different name at line " + std::to_string(line));
        }
        (*filePrefixes_)[prefix] = absPath;
    }

    bool isFilePrefix(const std::string& s) const {
        return filePrefixes_ && filePrefixes_->count(s) != 0;
    }

    bool foreignFile(const AstNode& n) const {
        return !n.srcFile.empty() && n.srcFile != currentFilePath_;
    }

    static bool bareName(const std::string& s) {
        return !s.empty() && s.find('.') == std::string::npos;
    }

    // struct:Name written before `shape Name` is that shape.
    std::string retagShapeStr(const std::string& t) const {
        if (t.empty() || shapeNames_.empty() || t.find("struct:") == std::string::npos) return t;
        std::string out;
        for (size_t i = 0; i < t.size();) {
            if (t.compare(i, 7, "struct:") == 0) {
                size_t k = i + 7;
                while (k < t.size()) {
                    unsigned char c = (unsigned char)t[k];
                    if (std::isalnum(c) || c == '_' || t[k] == '.') k++;
                    else break;
                }
                std::string name = t.substr(i + 7, k - (i + 7));
                if (shapeNames_.count(name)) out += "shape:" + name;
                else out += t.substr(i, k - i);
                i = k;
            } else {
                out += t[i++];
            }
        }
        return out;
    }

    void retagShapeNode(AstNode& n) {
        n.declType = retagShapeStr(n.declType);
        n.fnReturnType = retagShapeStr(n.fnReturnType);
        n.receiverType = retagShapeStr(n.receiverType);
        for (std::string& p : n.paramTypes) p = retagShapeStr(p);
        if ((n.type == AstNode::Type::ExprNew || n.type == AstNode::Type::ExprSizeof) && !n.value.empty()) {
            n.value = retagShapeStr(n.value);
        }
        for (AstNode& c : n.children) retagShapeNode(c);
        for (AstNode& d : n.paramDefaults) retagShapeNode(d);
    }

    void retagShapes(std::vector<AstNode>& ast) {
        for (AstNode& n : ast) retagShapeNode(n);
    }

    bool ownsName(const std::string& s) const {
        return ownFns_.count(s) || ownStructs_.count(s) || ownEnums_.count(s) || ownGlobals_.count(s) ||
               ownAliases_.count(s);
    }

    std::string qualifyTypeStr(const std::string& t) const {
        if (t.empty()) return t;
        std::string out;
        for (size_t i = 0; i < t.size();) {
            size_t n = 0;
            const std::set<std::string>* set = nullptr;
            if (t.compare(i, 6, "shape:") == 0) { n = 6; set = &ownShapes_; }
            else if (t.compare(i, 7, "struct:") == 0) { n = 7; set = &ownStructs_; }
            else if (t.compare(i, 5, "enum:") == 0) { n = 5; set = &ownEnums_; }
            if (!set) { out += t[i++]; continue; }
            size_t k = i + n;
            while (k < t.size()) {
                unsigned char c = (unsigned char)t[k];
                if (std::isalnum(c) || c == '_' || t[k] == '.') k++;
                else break;
            }
            std::string name = t.substr(i + n, k - (i + n));
            // A use parsed before this file's shape was written is still
            // struct:Name. It names the shape, so the prefix lands on shape:.
            if (bareName(name) && ownShapes_.count(name) && !filePrefix_.empty() &&
                (set == &ownShapes_ || set == &ownStructs_)) {
                out += "shape:" + filePrefix_ + "." + name;
            } else {
                out += t.substr(i, n);
                if (bareName(name) && !filePrefix_.empty() && set->count(name)) {
                    out += filePrefix_ + "." + name;
                } else if (bareName(name) && sharedExports_) {
                    // Snap in buffer.nxa -> state.Snap when state exported it.
                    auto it = sharedExports_->find(name);
                    if (it != sharedExports_->end() && !it->second.empty()) out += it->second;
                    else out += name;
                } else {
                    out += name;
                }
            }
            i = k;
        }
        return out;
    }

    void rewriteTypeFields(AstNode& n) {
        n.declType = qualifyTypeStr(n.declType);
        n.fnReturnType = qualifyTypeStr(n.fnReturnType);
        n.receiverType = qualifyTypeStr(n.receiverType);
        for (std::string& p : n.paramTypes) p = qualifyTypeStr(p);
        if ((n.type == AstNode::Type::ExprNew || n.type == AstNode::Type::ExprSizeof) && !n.value.empty()) {
            n.value = qualifyTypeStr(n.value);
        }
    }

    void noteSharedExport(const std::string& bare, const std::string& qualified) {
        if (!sharedExports_ || bare.empty() || qualified.empty()) return;
        auto it = sharedExports_->find(bare);
        if (it == sharedExports_->end()) {
            (*sharedExports_)[bare] = qualified;
        } else if (it->second != qualified) {
            it->second = "";  // ambiguous across two included files
        }
    }

    // Resolve a bare name to prefix.name when this file owns it, or when exactly
    // one included file exported it. Entry-file names and locals stay bare.
    void takeQualifiedName(std::string& s, const std::set<std::string>& locals) const {
        if (!bareName(s) || locals.count(s)) return;
        if (ownsName(s) && !filePrefix_.empty()) {
            s = filePrefix_ + "." + s;
            return;
        }
        if (entryOwns_.count(s)) return;
        if (!sharedExports_) return;
        auto it = sharedExports_->find(s);
        if (it != sharedExports_->end() && !it->second.empty()) s = it->second;
    }

    void rewriteUse(AstNode& n, const std::set<std::string>& locals) {
        auto take = [&](std::string& s) { takeQualifiedName(s, locals); };
        switch (n.type) {
            case AstNode::Type::FnCall:
                if (n.initValue != ".") take(n.value);
                break;
            case AstNode::Type::ThreadSpawn:
                // thread.spawn(job()) with no arguments keeps the bare name
                // on the node itself rather than in a call child.
                if (n.children.empty() && !n.value.empty()) take(n.value);
                break;
            case AstNode::Type::ExprVarRef: {
                // Option[int] as a type name in an expression (Option[int].None).
                size_t br = n.value.find('[');
                if (br != std::string::npos) {
                    std::string base = n.value.substr(0, br);
                    takeQualifiedName(base, locals);
                    n.value = base + n.value.substr(br);
                    break;
                }
                take(n.value);
                break;
            }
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
                take(n.value);
                break;
            case AstNode::Type::ExprStructLit:
            case AstNode::Type::ExprEnumLit:
            case AstNode::Type::LetDestructure: {
                // Slot[int] / Option[int]: the file's name lands on Slot / Option.
                size_t br = n.value.find('[');
                std::string base = br == std::string::npos ? n.value : n.value.substr(0, br);
                takeQualifiedName(base, locals);
                n.value = base + (br == std::string::npos ? std::string() : n.value.substr(br));
                break;
            }
            case AstNode::Type::SwitchCase:
                if (n.caseIsEnum) {
                    size_t br = n.value.find('[');
                    std::string base = br == std::string::npos ? n.value : n.value.substr(0, br);
                    takeQualifiedName(base, locals);
                    n.value = base + (br == std::string::npos ? std::string() : n.value.substr(br));
                }
                break;
            default:
                break;
        }
    }

    void rewriteNode(AstNode& n, const std::set<std::string>& locals) {
        rewriteTypeFields(n);
        rewriteUse(n, locals);
        if (n.type == AstNode::Type::Function || n.type == AstNode::Type::ExprLambda) {
            for (AstNode& d : n.paramDefaults) rewriteNode(d, locals);
            std::set<std::string> inner = locals;
            for (const std::string& p : n.paramNames) inner.insert(p);
            rewriteStmtList(n.children, inner);
            return;
        }
        if (n.type == AstNode::Type::Block || n.type == AstNode::Type::SwitchCase) {
            rewriteStmtList(n.children, locals);
            return;
        }
        if (n.type == AstNode::Type::For) {
            if (!n.children.empty()) rewriteNode(n.children[0], locals);
            std::set<std::string> inner = locals;
            if (!n.value.empty()) inner.insert(n.value);
            for (size_t i = 1; i < n.children.size(); i++) rewriteNode(n.children[i], inner);
            return;
        }
        if (n.type == AstNode::Type::ForIn) {
            if (!n.children.empty()) rewriteNode(n.children[0], locals);
            std::set<std::string> inner = locals;
            if (!n.value.empty()) inner.insert(n.value);
            if (!n.initValue.empty()) inner.insert(n.initValue);
            for (size_t i = 1; i < n.children.size(); i++) rewriteNode(n.children[i], inner);
            return;
        }
        if (n.type == AstNode::Type::TryCatch) {
            if (!n.children.empty()) rewriteNode(n.children[0], locals);
            std::set<std::string> inner = locals;
            if (!n.value.empty()) inner.insert(n.value);
            for (size_t i = 1; i < n.children.size(); i++) rewriteNode(n.children[i], inner);
            return;
        }
        for (AstNode& c : n.children) rewriteNode(c, locals);
        for (AstNode& d : n.paramDefaults) rewriteNode(d, locals);
    }

    void rewriteStmtList(std::vector<AstNode>& stmts, std::set<std::string> locals) {
        for (AstNode& s : stmts) {
            // Included nodes are rewritten here too: qualifyIncluded only
            // renames declarations, then the entry file's rewriteImportedUses
            // resolves every bare use once all exports are known.
            rewriteNode(s, locals);
            if (s.type == AstNode::Type::Variable && bareName(s.value)) locals.insert(s.value);
            // Prefixed globals (state.L) still bind the local name for later
            // statements in this list? No -- they are declarations, not locals.
            // Loop vars and lets use bare names in the same file's body.
            if (s.type == AstNode::Type::LetDestructure) {
                for (size_t i = 0; i < s.paramNames.size(); i++) {
                    locals.insert(i < s.paramTypes.size() ? s.paramTypes[i] : s.paramNames[i]);
                }
            }
        }
    }

    // Give this included file its own names. Nested includes are already named
    // and are left alone; their srcFile is the other file. Bare uses are
    // rewritten later in rewriteImportedUses once every include has exported.
    void qualifyIncluded(std::vector<AstNode>& ast) {
        ownFns_.clear();
        ownStructs_.clear();
        ownEnums_.clear();
        ownGlobals_.clear();
        ownShapes_.clear();
        ownAliases_.clear();
        for (AstNode& n : ast) {
            if (foreignFile(n)) continue;
            if (n.type == AstNode::Type::MainFunction) {
                throw std::runtime_error(currentFilePath_ + ": an included file cannot declare fn main");
            }
            if (n.type == AstNode::Type::Function && !n.isExtern && n.receiverType.empty() && bareName(n.value)) {
                ownFns_.insert(n.value);
                std::string q = filePrefix_ + "." + n.value;
                noteSharedExport(n.value, q);
                n.value = q;
            } else if (n.type == AstNode::Type::StructDef && bareName(n.value)) {
                ownStructs_.insert(n.value);
                std::string q = filePrefix_ + "." + n.value;
                noteSharedExport(n.value, q);
                n.value = q;
            } else if (n.type == AstNode::Type::EnumDef && bareName(n.value)) {
                ownEnums_.insert(n.value);
                std::string q = filePrefix_ + "." + n.value;
                noteSharedExport(n.value, q);
                n.value = q;
            } else if (n.type == AstNode::Type::ShapeDef && bareName(n.value)) {
                ownShapes_.insert(n.value);
                std::string q = filePrefix_ + "." + n.value;
                noteSharedExport(n.value, q);
                n.value = q;
            } else if (n.type == AstNode::Type::TypeAlias && bareName(n.value)) {
                ownAliases_.insert(n.value);
                // Uses already expanded to the real type. The alias name itself
                // is prefixed so the parent can write lib.Id or lib.Dict[int].
                std::string old = n.value;
                std::string q = filePrefix_ + "." + n.value;
                noteSharedExport(old, q);
                n.value = q;
                auto it = typeAliases_.find(old);
                if (it != typeAliases_.end()) {
                    typeAliases_[n.value] = it->second;
                    typeAliases_.erase(it);
                }
                auto git = genericTypeAliases_.find(old);
                if (git != genericTypeAliases_.end()) {
                    genericTypeAliases_[n.value] = std::move(git->second);
                    genericTypeAliases_.erase(git);
                }
            } else if (n.type == AstNode::Type::Variable && bareName(n.value)) {
                ownGlobals_.insert(n.value);
                std::string q = filePrefix_ + "." + n.value;
                noteSharedExport(n.value, q);
                n.value = q;
            }
            // Types written in this file (Config, Color) become prefix.Config.
            rewriteTypeFields(n);
            for (AstNode& c : n.children) rewriteTypeFieldsDeep(c);
            for (AstNode& d : n.paramDefaults) rewriteTypeFieldsDeep(d);
        }
        // Own names first: a.load() inside a.nxa, even when b also exports load
        // (sharedExports_ marks that bare name ambiguous). Cross-file bare uses
        // of unique exports are filled in later by rewriteImportedUses.
        rewriteStmtList(ast, {});
    }

    void rewriteTypeFieldsDeep(AstNode& n) {
        rewriteTypeFields(n);
        for (AstNode& c : n.children) rewriteTypeFieldsDeep(c);
        for (AstNode& d : n.paramDefaults) rewriteTypeFieldsDeep(d);
    }

    // Entry file: rewrite remaining bare uses that uniquely name an included
    // declaration (state.L written as L from editor.nxa).
    void rewriteImportedUses(std::vector<AstNode>& ast) {
        rewriteStmtList(ast, {});
    }

    // Expands a file's macros in place; returns what it leaves defined. A file with no
    // directive, no predefined macro's name and no include that brings a macro is left
    // exactly as it was lexed.
    NexaMacroTable expandFileMacros(std::vector<Token>& toks, const std::string& file) {
        NexaMacroTable table;
        bool any = NexaMacroExpander::needed(toks, &macroCache_->predefined);
        auto include = [this, &file](const Token& t) -> const NexaMacroTable* { return includeMacros(t, file); };
        if (!any) {
            for (const Token& t : toks) {
                if (t.type != TokenType::Include) continue;
                const NexaMacroTable* m = include(t);
                if (m && !m->empty()) {
                    any = true;
                    break;
                }
            }
        }
        if (!any) return table;
        NexaMacroExpander ex(table, file, macroCache_);
        ex.setHasInclude([this, &file](const std::string& raw) { return hasIncludeFor(raw, file); });
        toks = ex.run(toks, include);
        return table;
    }

    // The .nxa an #include names, as parseInclude finds it; "" for std modules, C/C++
    // headers and anything that is not there (parseInclude reports those).
    std::string resolveNxaInclude(const std::string& raw, const std::string& fromFile) const {
        const size_t angleStart = raw.find('<'), angleEnd = raw.find('>');
        const size_t quoteStart = raw.find('"'), quoteEnd = raw.rfind('"');
        std::error_code ec;
        if (angleStart != std::string::npos && angleEnd != std::string::npos && angleEnd > angleStart) {
            const std::string path = raw.substr(angleStart + 1, angleEnd - angleStart - 1);
            if (path.compare(0, 4, "std/") == 0 || isCppHeaderIncludePath(path) || isBareCppStdHeader(path)) return "";
            std::string pkgPath = path;
            if (pkgPath.size() < 4 || pkgPath.substr(pkgPath.size() - 4) != ".nxa") pkgPath += ".nxa";
            if (!packagePaths_) return "";
            for (const std::string& root : *packagePaths_) {
                const std::filesystem::path full = std::filesystem::path(root) / pkgPath;
                if (std::filesystem::is_regular_file(full, ec)) return std::filesystem::absolute(full).string();
            }
            return "";
        }
        if (quoteStart != std::string::npos && quoteEnd != std::string::npos && quoteEnd > quoteStart) {
            const std::string relPath = raw.substr(quoteStart + 1, quoteEnd - quoteStart - 1);
            if (isCppHeaderIncludePath(relPath) || isCSourcePath(relPath) || isCxxSourcePath(relPath)) return "";
            std::filesystem::path resolved;
            if (!relPath.empty() && (relPath[0] == '/' || (relPath.size() > 1 && relPath[1] == ':'))) {
                resolved = relPath;
            } else {
                resolved = (std::filesystem::path(fromFile).parent_path() / relPath).lexically_normal();
            }
            const std::string absPath = std::filesystem::absolute(resolved).string();
            return std::filesystem::is_regular_file(absPath, ec) ? absPath : "";
        }
        return "";
    }

    // __has_include: whether an #include of `raw` (with its <> or "") would find what it
    // names. A std module is there when it is one; a .nxa or a header in quotes when the
    // file is; <vector> or <stdio.h> when it is a C or C++ standard header; any other
    // <header> when it is in a package folder, since only the C++ compiler knows its own.
    bool hasIncludeFor(const std::string& raw, const std::string& fromFile) const {
        if (raw.size() < 3) return false;
        const std::string path = raw.substr(1, raw.size() - 2);
        std::error_code ec;
        if (raw[0] == '"') {
            if (isCppHeaderIncludePath(path) || isCSourcePath(path) || isCxxSourcePath(path)) {
                const std::filesystem::path p = !path.empty() && (path[0] == '/' || (path.size() > 1 && path[1] == ':'))
                    ? std::filesystem::path(path)
                    : std::filesystem::path(fromFile).parent_path() / path;
                return std::filesystem::is_regular_file(p, ec);
            }
            return !resolveNxaInclude(raw, fromFile).empty();
        }
        if (path.compare(0, 4, "std/") == 0) return isKnownStdModule(path);
        if (isBareCppStdHeader(path)) return true;
        if (isCppHeaderIncludePath(path)) {
            static const char* kC[] = {"assert.h", "complex.h", "ctype.h", "errno.h", "fenv.h", "float.h",
                                       "inttypes.h", "iso646.h", "limits.h", "locale.h", "math.h", "setjmp.h",
                                       "signal.h", "stdalign.h", "stdarg.h", "stdbool.h", "stddef.h", "stdint.h",
                                       "stdio.h", "stdlib.h", "string.h", "tgmath.h", "time.h", "uchar.h",
                                       "wchar.h", "wctype.h", nullptr};
            for (int i = 0; kC[i]; i++) {
                if (path == kC[i]) return true;
            }
            if (!packagePaths_) return false;
            for (const std::string& root : *packagePaths_) {
                if (std::filesystem::is_regular_file(std::filesystem::path(root) / path, ec)) return true;
            }
            return false;
        }
        return !resolveNxaInclude(raw, fromFile).empty();
    }

    // What the .nxa an #include names leaves defined, reading (and expanding) it the
    // first time. The include later parses those same tokens.
    const NexaMacroTable* includeMacros(const Token& t, const std::string& fromFile) {
        const std::string absPath = resolveNxaInclude(t.value, fromFile);
        if (absPath.empty()) return nullptr;
        auto it = macroCache_->files.find(absPath);
        if (it != macroCache_->files.end()) return it->second.done ? &it->second.macros : nullptr;
        std::ifstream in(absPath, std::ios::binary);
        if (!in) return nullptr;
        std::stringstream buf;
        buf << in.rdbuf();
        NexaMacroFile& f = macroCache_->files[absPath];
        std::vector<Token> toks = Lexer(buf.str(), absPath).tokenize();
        NexaMacroTable macros = expandFileMacros(toks, absPath);
        f.tokens = std::move(toks);
        f.macros = std::move(macros);
        f.done = true;
        return &f.macros;
    }

    // An included file's tokens: the expanded ones includeMacros kept, or lexed now.
    std::vector<Token> includeTokens(const std::string& absPath, const std::string& text, bool& expanded) {
        auto it = macroCache_->files.find(absPath);
        if (it != macroCache_->files.end() && it->second.done && !it->second.taken) {
            it->second.taken = true;
            expanded = true;
            return std::move(it->second.tokens);
        }
        expanded = false;
        return Lexer(text, absPath).tokenize();
    }

    std::vector<AstNode> parseInclude() {
        const Token& t = advance();
        std::string raw = t.value;
        size_t angleStart = raw.find('<');
        size_t angleEnd = raw.find('>');
        size_t quoteStart = raw.find('"');
        size_t quoteEnd = raw.rfind('"');

        if (angleStart != std::string::npos && angleEnd != std::string::npos && angleEnd > angleStart) {
            std::string path = raw.substr(angleStart + 1, angleEnd - angleStart - 1);
            if (path.size() >= 4 && path.substr(0, 4) == "std/") {
                if (path == "std/wait") {
                    throw std::runtime_error("std/wait has been removed; use #include <std/time>");
                }
                // The wire is one module now. http.*, tcp.* and udp.* all come
                // from std/network and keep their prefixes, so the only thing
                // an old program has to change is the include line -- and it is
                // told so here rather than failing at the first http.get.
                if (path == "std/http" || path == "std/tcp") {
                    throw std::runtime_error(path + " moved into std/network; use #include <std/network>"
                                             " at line " + std::to_string(t.line));
                }
                // A misspelled std module used to be accepted silently; the program then
                // failed later with "json.* requires #include <std/json>" pointing at code
                // that looked correct. Reject the include itself instead.
                if (!isKnownStdModule(path)) {
                    NexaSuggest near(path);
                    for (const std::string& m : knownStdModules()) near.consider(m);
                    throw std::runtime_error("Unknown module '" + path + "'" + near.text() + " at line " + std::to_string(t.line) +
                                             ". Valid modules: " + knownStdModuleList());
                }
                // #include <std/io> - built-in module
                modules_.enable(path);
                if (path == "std/ui") modules_.enable("std/gfx");
                return {{AstNode::Type::Include, path, {}}};
            }
            if (isCppHeaderIncludePath(path) || isBareCppStdHeader(path)) {
                modules_.noteCppHeader(path);
                return {{AstNode::Type::CppHeaderInclude, trimIncludeRaw(raw), {}}};
            }
            // #include <pkg/module> - package
            std::string pkgPath = path;
            if (pkgPath.size() < 4 || pkgPath.substr(pkgPath.size() - 4) != ".nxa") pkgPath += ".nxa";
            if (packagePaths_) {
                for (const std::string& root : *packagePaths_) {
                    std::filesystem::path full = std::filesystem::path(root) / pkgPath;
                    std::ifstream in(full);
                    if (in) {
                        std::string absPath = std::filesystem::absolute(full).string();
                        if (includedFiles_) {
                            if (includedFiles_->count(absPath)) return {};
                            includedFiles_->insert(absPath);
                        }
                        std::stringstream buf;
                        buf << in.rdbuf();
                        in.close();
                        bool expanded = false;
                        std::vector<Token> subTokens = includeTokens(absPath, buf.str(), expanded);
                        std::string alias = includeAlias(raw, angleEnd, t.line);
                        std::string prefix = alias.empty() ? std::filesystem::path(absPath).stem().string() : alias;
                        claimFilePrefix(prefix, absPath, t.line);
                        Parser subParser(std::move(subTokens), modules_, absPath, includedFiles_, packagePaths_,
                                         prefix, filePrefixes_, sharedExports_, macroCache_);
                        subParser.tokensExpanded_ = expanded;
                        return subParser.parse();
                    }
                }
            }
            throw std::runtime_error("Cannot find package: " + path);
        }
        if (quoteStart != std::string::npos && quoteEnd != std::string::npos && quoteEnd > quoteStart) {
            // #include "file.nxa" - file include
            std::string relPath = raw.substr(quoteStart + 1, quoteEnd - quoteStart - 1);
            std::filesystem::path resolved;
            if (!relPath.empty() && (relPath[0] == '/' || (relPath.size() > 1 && relPath[1] == ':'))) {
                resolved = relPath;
            } else {
                std::filesystem::path base = std::filesystem::path(currentFilePath_).parent_path();
                resolved = (base / relPath).lexically_normal();
            }
            std::string absPath = std::filesystem::absolute(resolved).string();
            if (isCSourcePath(relPath)) {
                std::error_code ec;
                if (!std::filesystem::is_regular_file(absPath, ec)) {
                    throw std::runtime_error("Cannot open C file: " + absPath);
                }
                if (includedFiles_) {
                    if (includedFiles_->count(absPath)) return {};
                    includedFiles_->insert(absPath);
                }
                std::vector<AstNode> out;
                if (!includeCFile(absPath, true, out)) {
                    // Its header is written for C++ as well: included as it is.
                    const std::string h = std::filesystem::path(absPath).replace_extension(".h").generic_string();
                    noteCxxFile(h);
                    modules_.noteLocalHeader();
                    out.push_back({AstNode::Type::CppHeaderInclude, "#include \"" + h + "\"", {}});
                }
                return out;
            }
            if (isCxxSourcePath(relPath)) {
                // #include "lib.cpp": with a header beside it, the header is what the
                // program sees and lib.cpp is compiled on its own; without one, it is
                // C++ already, and goes into the program as it is.
                std::error_code ec;
                if (!std::filesystem::is_regular_file(absPath, ec)) {
                    throw std::runtime_error("Cannot open C++ file: " + absPath);
                }
                if (includedFiles_) {
                    if (includedFiles_->count(absPath)) return {};
                    includedFiles_->insert(absPath);
                }
                noteCxxFile(absPath);
                modules_.noteLocalHeader();
                std::string header;
                for (const char* e : {".hpp", ".h", ".hh", ".hxx"}) {
                    const std::filesystem::path h = std::filesystem::path(absPath).replace_extension(e);
                    if (std::filesystem::is_regular_file(h, ec)) {
                        header = std::filesystem::absolute(h, ec).string();
                        break;
                    }
                }
                if (header.empty()) {
                    return {{AstNode::Type::CppHeaderInclude,
                             "#include \"" + std::filesystem::path(absPath).generic_string() + "\"", {}}};
                }
                modules_.addCUnit(absPath, "", true);
                if (includedFiles_) {
                    if (includedFiles_->count(header)) return {};
                    includedFiles_->insert(header);
                }
                noteCxxFile(header);
                return {{AstNode::Type::CppHeaderInclude,
                         "#include \"" + std::filesystem::path(header).generic_string() + "\"", {}}};
            }
            if (isCppHeaderIncludePath(relPath)) {
                std::ifstream in(absPath);
                if (!in) {
                    throw std::runtime_error("Cannot open header: " + absPath);
                }
                in.close();
                if (includedFiles_) {
                    if (includedFiles_->count(absPath)) return {};
                    includedFiles_->insert(absPath);
                }
                {
                    const std::string ext = std::filesystem::path(absPath).extension().string();
                    std::vector<AstNode> out;
                    if ((ext == ".h" || ext == ".H") && includeCFile(absPath, false, out)) return out;
                }
                noteCxxFile(absPath);
                includeCxxSourceBeside(absPath);
                modules_.noteLocalHeader();
                std::string gen = std::string("#include \"") + std::filesystem::path(absPath).generic_string() + "\"";
                return {{AstNode::Type::CppHeaderInclude, gen, {}}};
            }
            if (includedFiles_) {
                if (includedFiles_->count(absPath)) return {};  // already included, skip
                includedFiles_->insert(absPath);
            }
            std::ifstream in(absPath);
            if (!in) {
                throw std::runtime_error("Cannot open included file: " + absPath);
            }
            std::stringstream buf;
            buf << in.rdbuf();
            in.close();
            bool expanded = false;
            std::vector<Token> subTokens = includeTokens(absPath, buf.str(), expanded);
            std::string alias = includeAlias(raw, quoteEnd, t.line);
            std::string prefix = alias.empty() ? std::filesystem::path(absPath).stem().string() : alias;
            claimFilePrefix(prefix, absPath, t.line);
            Parser subParser(std::move(subTokens), modules_, absPath, includedFiles_, packagePaths_,
                             prefix, filePrefixes_, sharedExports_, macroCache_);
            subParser.tokensExpanded_ = expanded;
            return subParser.parse();
        }
        throw std::runtime_error("Invalid #include at line " + std::to_string(t.line));
    }

    std::string parseMainArgsSliceType() {
        size_t bracketLine = peek().line;
        if (!match(TokenType::LBracket)) {
            throw std::runtime_error("Expected '[' starting []string slice type at line " + std::to_string(bracketLine));
        }
        if (!match(TokenType::RBracket)) {
            throw std::runtime_error("Expected ']' in []string at line " + std::to_string(peek().line));
        }
        const Token& elem = peek();
        if (elem.type != TokenType::Identifier || elem.value != "string") {
            throw std::runtime_error("main parameter type must be []string at line " + std::to_string(elem.line));
        }
        advance();
        return "[]string";
    }

    AstNode parseMainFunction() {
        size_t line = peek().line;
        if (!match(TokenType::Fn)) {
            throw std::runtime_error("Expected 'fn' at line " + std::to_string(line));
        }
        if (!match(TokenType::Main)) {
            throw std::runtime_error("Expected 'main' at line " + std::to_string(line));
        }
        if (!match(TokenType::LParen)) {
            throw std::runtime_error("Expected '(' at line " + std::to_string(line));
        }

        AstNode mainNode{AstNode::Type::MainFunction, "", {}};
        if (peek().type != TokenType::RParen) {
            const Token& argTok = peek();
            if (argTok.type != TokenType::Identifier) {
                throw std::runtime_error("Expected parameter name at line " + std::to_string(argTok.line));
            }
            std::string pname = argTok.value;
            advance();
            if (!match(TokenType::Colon)) {
                throw std::runtime_error("Expected ':' after parameter name at line " + std::to_string(peek().line));
            }
            std::string ptype = parseMainArgsSliceType();
            mainNode.paramNames.push_back(std::move(pname));
            mainNode.paramTypes.push_back(std::move(ptype));
            if (peek().type == TokenType::Comma) {
                throw std::runtime_error(
                    "fn main accepts at most one parameter (args: []string) at line " + std::to_string(peek().line));
            }
        }
        if (!match(TokenType::RParen)) {
            throw std::runtime_error("Expected ')' after main(…) at line " + std::to_string(peek().line));
        }

        std::string mainReturnType;
        if (match(TokenType::Colon)) {
            mainReturnType = parseTypeName();
        }
        if (!match(TokenType::LBrace)) {
            throw std::runtime_error("Expected '{' at line " + std::to_string(peek().line));
        }

        mainNode.fnReturnType = std::move(mainReturnType);
        mainNode.children = parseBlock();
        if (!match(TokenType::RBrace)) {
            throw std::runtime_error("Expected '}' at line " + std::to_string(peek().line));
        }

        return mainNode;
    }

    AstNode parseFunction() {
        size_t line = peek().line;
        if (!match(TokenType::Fn)) {
            throw std::runtime_error("Expected 'fn' at line " + std::to_string(line));
        }
        const Token& nameTok = peek();
        if (nameTok.type != TokenType::Identifier) {
            throw std::runtime_error("Expected function name at line " + std::to_string(nameTok.line));
        }
        advance();
        std::string name = nameTok.value;
        if (name == "main") {
            throw std::runtime_error("Use fn main() for entry point at line " + std::to_string(line));
        }
        std::vector<std::string> typeParams;
        std::vector<std::string> typeParamBounds;
        if (peek().type == TokenType::LBracket) {
            typeParams = parseTypeParams(line, &typeParamBounds);
        }
        if (!match(TokenType::LParen)) {
            throw std::runtime_error("Expected '(' at line " + std::to_string(peek().line));
        }
        std::vector<std::string> params;
        std::vector<std::string> types;
        std::vector<bool> hasDefault;
        std::vector<AstNode> defaults;
        bool seenDefault = false;
        if (peek().type != TokenType::RParen) {
            for (;;) {
                const Token& p = peek();
                if (p.type != TokenType::Identifier) {
                    throw std::runtime_error("Expected parameter name at line " + std::to_string(p.line));
                }
                params.push_back(p.value);
                advance();
                std::string ptype = "int";  // default type
                if (match(TokenType::Colon)) {
                    ptype = parseTypeName();
                }
                types.push_back(ptype);
                if (match(TokenType::Assign)) {
                    seenDefault = true;
                    hasDefault.push_back(true);
                    defaults.push_back(parseValueExpr());
                } else {
                    if (seenDefault) {
                        throw std::runtime_error(
                            "Parameter '" + params.back() + "' must have a default value (defaults must be trailing) at line " +
                            std::to_string(p.line));
                    }
                    hasDefault.push_back(false);
                    defaults.push_back(AstNode{AstNode::Type::ExprIntLiteral, "0", {}});
                }
                if (!match(TokenType::Comma) || peek().type == TokenType::RParen) break;  // a trailing comma is fine
            }
        }
        if (!match(TokenType::RParen)) {
            throw std::runtime_error("Expected ')' at line " + std::to_string(peek().line));
        }
        std::string fnReturnType;
        if (match(TokenType::Colon)) {
            fnReturnType = parseTypeName();
        }
        if (!match(TokenType::LBrace)) {
            throw std::runtime_error("Expected '{' at line " + std::to_string(peek().line));
        }
        AstNode fnNode{AstNode::Type::Function, name, {}};
        fnNode.fnReturnType = std::move(fnReturnType);
        fnNode.paramNames = std::move(params);
        fnNode.paramTypes = std::move(types);
        fnNode.paramHasDefault = std::move(hasDefault);
        fnNode.paramDefaults = std::move(defaults);
        fnNode.typeParams = std::move(typeParams);
        fnNode.typeParamBounds = std::move(typeParamBounds);
        fnNode.children = parseBlock();
        // A method keeps the struct's type names (struct Slot[T] { fn get(): T }).
        // A function clears the names it wrote itself.
        if (!typeParams.empty()) typeParamScope_.clear();
        if (!match(TokenType::RBrace)) {
            throw std::runtime_error("Expected '}' at line " + std::to_string(peek().line));
        }
        return fnNode;
    }

    // fn first[T] and fn put[K, V]. The names are types until the function ends.
    // When boundsOut is set, T: Drawable is allowed (functions only).
    std::vector<std::string> parseTypeParams(size_t line, std::vector<std::string>* boundsOut = nullptr) {
        if (!match(TokenType::LBracket)) {
            throw std::runtime_error("Expected '[' at line " + std::to_string(line));
        }
        if (peek().type == TokenType::RBracket) {
            throw std::runtime_error("Expected a type name at line " + std::to_string(peek().line));
        }
        std::vector<std::string> names;
        if (boundsOut) boundsOut->clear();
        typeParamScope_.clear();
        for (;;) {
            const Token& t = peek();
            if (t.type != TokenType::Identifier) {
                throw std::runtime_error("Expected a type name at line " + std::to_string(t.line));
            }
            if (isBuiltinTypeName(t.value) || typeAliases_.count(t.value) ||
                genericTypeAliases_.count(t.value) ||
                structNames_.count(t.value) || enumNames_.count(t.value) || shapeNames_.count(t.value)) {
                throw std::runtime_error("'" + t.value + "' is already a type at line " + std::to_string(t.line));
            }
            if (!typeParamScope_.insert(t.value).second) {
                throw std::runtime_error("Duplicate type name '" + t.value + "' at line " + std::to_string(t.line));
            }
            names.push_back(t.value);
            advance();
            std::string bound;
            if (match(TokenType::Colon)) {
                if (!boundsOut) {
                    throw std::runtime_error("a type bound is only for a function at line " +
                        std::to_string(peek().line));
                }
                const Token& s = peek();
                if (s.type != TokenType::Identifier) {
                    throw std::runtime_error("Expected a shape after ':' at line " + std::to_string(s.line));
                }
                advance();
                std::string sname = s.value;
                if (isFilePrefix(sname) && peek().type == TokenType::Dot) {
                    advance();
                    const Token& part = peek();
                    if (part.type != TokenType::Identifier) {
                        throw std::runtime_error("Expected a name after '" + sname + ".' at line " +
                            std::to_string(part.line));
                    }
                    advance();
                    sname = sname + "." + part.value;
                }
                if (!shapeNames_.count(sname)) {
                    throw std::runtime_error("'" + sname + "' is not a shape at line " + std::to_string(s.line));
                }
                bound = sname;
            }
            if (boundsOut) boundsOut->push_back(std::move(bound));
            if (!match(TokenType::Comma) || peek().type == TokenType::RBracket) break;
        }
        if (!match(TokenType::RBracket)) {
            throw std::runtime_error("Expected ']' after the type name at line " + std::to_string(peek().line));
        }
        return names;
    }

    static bool isBuiltinTypeName(const std::string& v) {
        return v == "int" || v == "short" || v == "long" || v == "size_t" || v == "string" ||
               v == "bool" || v == "float" || v == "float64" || v == "float32" || v == "char" || v == "void" ||
               v == "unsigned" || v == "map" || v == "Result" || v == "result" ||
               v == "Json" || v == "json";
    }

    AstNode parseExternFunction() {
        size_t line = peek().line;
        if (!match(TokenType::Extern)) {
            throw std::runtime_error("Expected 'extern' at line " + std::to_string(line));
        }
        if (!match(TokenType::Fn)) {
            throw std::runtime_error("Expected 'fn' after extern at line " + std::to_string(peek().line));
        }
        const Token& nameTok = peek();
        if (nameTok.type != TokenType::Identifier) {
            throw std::runtime_error("Expected function name at line " + std::to_string(nameTok.line));
        }
        advance();
        std::string name = nameTok.value;
        if (name == "main") {
            throw std::runtime_error("extern fn cannot be named main at line " + std::to_string(line));
        }
        if (!match(TokenType::LParen)) {
            throw std::runtime_error("Expected '(' at line " + std::to_string(peek().line));
        }
        std::vector<std::string> params;
        std::vector<std::string> types;
        if (peek().type != TokenType::RParen && peek().type != TokenType::Ellipsis) {
            for (;;) {
                const Token& p = peek();
                if (p.type != TokenType::Identifier) {
                    throw std::runtime_error("Expected parameter name at line " + std::to_string(p.line));
                }
                params.push_back(p.value);
                advance();
                std::string ptype = "int";
                if (match(TokenType::Colon)) {
                    ptype = parseTypeName();
                }
                if (match(TokenType::Assign)) {
                    throw std::runtime_error("extern fn parameters cannot have default values at line " + std::to_string(peek().line));
                }
                types.push_back(ptype);
                if (peek().type == TokenType::Ellipsis) break;
                if (!match(TokenType::Comma)) break;
            }
        }
        bool variadic = match(TokenType::Ellipsis);
        if (!match(TokenType::RParen)) {
            throw std::runtime_error("Expected ')' at line " + std::to_string(peek().line));
        }
        if (!match(TokenType::Colon)) {
            throw std::runtime_error("extern fn requires an explicit return type (e.g. : int or : void) at line " + std::to_string(peek().line));
        }
        std::string fnReturnType = parseTypeName();
        if (!match(TokenType::Semicolon)) {
            throw std::runtime_error("Expected ';' after extern fn declaration at line " + std::to_string(peek().line));
        }
        AstNode fnNode{AstNode::Type::Function, name, {}};
        fnNode.isExtern = true;
        fnNode.isVariadic = variadic;
        fnNode.fnReturnType = std::move(fnReturnType);
        fnNode.paramNames = std::move(params);
        fnNode.paramTypes = std::move(types);
        return fnNode;
    }

    std::vector<AstNode> parseBlock(AstNode* parentIf = nullptr, bool singleStatement = false) {
        std::vector<AstNode> stmts;
        while (pos_ < tokens_.size()) {
            const Token& t = peek();
            if (t.type == TokenType::RBrace) break;
            if (singleStatement && t.type == TokenType::Semicolon) { advance(); break; }
            // An empty statement in a block: skipped, as at the top level. A braceless
            // body may not be one (`if (x);` stays the error above, C's classic slip).
            if (t.type == TokenType::Semicolon) { advance(); continue; }
            size_t before = stmts.size();
            const size_t stmtLine = t.line;
            if (t.type == TokenType::Let) {
                stmts.push_back(parseVariable());
            } else if (t.type == TokenType::If) {
                stmts.push_back(parseIf());
            } else if (t.type == TokenType::Else) {
                AstNode* attachTo = nullptr;
                if (!stmts.empty() && stmts.back().type == AstNode::Type::IfElse) {
                    attachTo = &stmts.back();
                } else if (stmts.empty() && parentIf && parentIf->type == AstNode::Type::IfElse) {
                    attachTo = parentIf;
                }
                if (!attachTo) {
                    throw std::runtime_error("else without matching if at line " + std::to_string(t.line));
                }
                advance();
                if (peek().type == TokenType::If) {
                    AstNode elseIfPart = parseIf();
                    attachTo->children.push_back(elseIfPart);
                } else {
                    if (!match(TokenType::LBrace)) {
                        throw std::runtime_error("Expected '{' after else at line " + std::to_string(peek().line));
                    }
                    AstNode elseBlock{AstNode::Type::Block, "", {}};
                    elseBlock.children = parseBlock();
                    attachTo->children.push_back(elseBlock);
                    if (!match(TokenType::RBrace)) {
                        throw std::runtime_error("Expected '}' at line " + std::to_string(peek().line));
                    }
                }
            } else if (t.type == TokenType::Switch) {
                stmts.push_back(parseSwitch());
            } else if (t.type == TokenType::Match) {
                stmts.push_back(parseMatch());
            } else if (t.type == TokenType::While) {
                stmts.push_back(parseWhile());
            } else if (t.type == TokenType::For) {
                stmts.push_back(parseFor());
            } else if (t.type == TokenType::Try) {
                stmts.push_back(parseTryCatch());
            } else if (t.type == TokenType::Throw) {
                stmts.push_back(parseThrowStmt());
            } else if (t.type == TokenType::InlineAsmBlock) {
                stmts.push_back(parseInlineAsm(false));
            } else if (t.type == TokenType::InlineCppBlock) {
                if (!modules_.inlineEnabled()) {
                    throw std::runtime_error("inline_cpp! requires #include <std/inline> at line " + std::to_string(t.line));
                }
                modules_.noteInlineCppBlock(peek().value);
                const Token& tok = peek();
                std::string body = tok.value;
                advance();
                AstNode node{AstNode::Type::InlineCpp, "", {}};
                node.value = std::move(body);
                stmts.push_back(std::move(node));
                if (peek().type == TokenType::Semicolon) advance();
            } else if (t.type == TokenType::Identifier && t.value == "io") {
                stmts.push_back(parseIoCall());
            } else if (t.type == TokenType::Identifier && t.value == "os" && osIsModule()) {
                stmts.push_back(parseOsCall());
            } else if (t.type == TokenType::Identifier && t.value == "dll") {
                stmts.push_back(parseDllCall());
            } else if (t.type == TokenType::Identifier && t.value == "file") {
                stmts.push_back(parseFileCall());
            } else if (t.type == TokenType::Identifier && t.value == "thread") {
                stmts.push_back(parseThreadCall());
            } else if (t.type == TokenType::Identifier && t.value == "time") {
                stmts.push_back(parseTimeCall());
            } else if (t.type == TokenType::Identifier && t.value == "random") {
                stmts.push_back(parseRandomCall());
            } else if (t.type == TokenType::Identifier && t.value == "term") {
                stmts.push_back(parseTermStmt());
            } else if (t.type == TokenType::Identifier && t.value == "gfx") {
                stmts.push_back(parseGfxCall(true));
            } else if (t.type == TokenType::Identifier && t.value == "gfx3d") {
                stmts.push_back(parseGfx3dCall(true));
            } else if (t.type == TokenType::Identifier && t.value == "ui" && pos_ + 1 < tokens_.size() &&
                       tokens_[pos_ + 1].type == TokenType::Dot) {
                stmts.push_back(parseUiCall(true));
            } else if (t.type == TokenType::Identifier && pos_ + 1 < tokens_.size() &&
                       (tokens_[pos_ + 1].type == TokenType::Dot || tokens_[pos_ + 1].type == TokenType::Arrow)) {
                const Token& id2 = tokens_[pos_ + 2];
                bool isPathFile = tokens_[pos_ + 1].type == TokenType::Dot &&
                    id2.type == TokenType::Identifier && (id2.value == "Write" || id2.value == "Append") &&
                    pos_ + 3 < tokens_.size() && tokens_[pos_ + 3].type == TokenType::LParen;
                if (isPathFile) {
                    stmts.push_back(parsePathVarFileCall());
                } else if (looksLikeDotMethodCallStmt()) {
                    stmts.push_back(parseExprStatement());
                } else {
                    stmts.push_back(parseMemberAssignment());
                }
            } else if (t.type == TokenType::Identifier && (t.value == "getprocessid" || t.value == "getpid") &&
                       pos_ + 1 < tokens_.size() && tokens_[pos_ + 1].type == TokenType::LParen) {
                stmts.push_back(parseOsGetProcessIdBareStmt());
            } else if (t.type == TokenType::Star) {
                stmts.push_back(parseDerefAssignment());
            } else if (t.type == TokenType::Delete) {
                stmts.push_back(parseDeleteStmt());
            } else if (t.type == TokenType::LParen || t.type == TokenType::Fn) {
                stmts.push_back(parseExprStatement());
            } else if (looksLikeStructLiteral()) {
                stmts.push_back(parseExprStatement());
            } else if (looksLikeQualifiedFnCall() ||
                       (t.type == TokenType::Identifier && pos_ + 1 < tokens_.size() &&
                        tokens_[pos_ + 1].type == TokenType::LParen)) {
                stmts.push_back(parseFnCall());
            } else if (t.type == TokenType::Goto) {
                stmts.push_back(parseGoto());
            } else if (t.type == TokenType::Identifier && pos_ + 1 < tokens_.size() &&
                       tokens_[pos_ + 1].type == TokenType::Colon) {
                stmts.push_back(parseLabel());
            } else if (t.type == TokenType::Identifier && pos_ + 1 < tokens_.size()) {
                TokenType next = tokens_[pos_ + 1].type;
                if (next == TokenType::LBracket) {
                    if (looksLikeIndexedDotCallStmt()) {
                        stmts.push_back(parseExprStatement());
                    } else {
                        stmts.push_back(parseIndexedAssignment());
                    }
                } else if (next == TokenType::Assign || next == TokenType::PlusAssign || next == TokenType::MinusAssign ||
                    next == TokenType::StarAssign || next == TokenType::SlashAssign || next == TokenType::PercentAssign ||
                    next == TokenType::BitAndAssign || next == TokenType::BitOrAssign || next == TokenType::BitXorAssign ||
                    next == TokenType::ShlAssign || next == TokenType::ShrAssign) {
                    stmts.push_back(parseAssignment());
                } else if (next == TokenType::PlusPlus || next == TokenType::MinusMinus) {
                    stmts.push_back(parseIncDec());
                } else {
                    throw std::runtime_error("Unexpected token at line " + std::to_string(t.line));
                }
            } else if (t.type == TokenType::Return) {
                stmts.push_back(parseReturn());
            } else if (t.type == TokenType::Break) {
                stmts.push_back(parseBreak());
            } else if (t.type == TokenType::Continue) {
                stmts.push_back(parseContinue());
            } else if (t.type == TokenType::Defer) {
                stmts.push_back(parseDefer());
            } else if (t.type == TokenType::Eof) {
                throw std::runtime_error("Unexpected end of file inside block (missing '}') at line " +
                                         std::to_string(t.line));
            } else {
                throw std::runtime_error(unexpectedToken(t));
            }
            for (size_t i = before; i < stmts.size(); ++i) stampSourceLoc(stmts[i], stmtLine);
            if (singleStatement && stmts.size() > before) break;
        }
        return stmts;
    }

    // Parse a braced block { ... } OR a single braceless statement (C-style),
    // returning a Block node either way.
    AstNode parseBody(AstNode* parentIf = nullptr) {
        NestGuard guard(*this, peek().line);
        AstNode block{AstNode::Type::Block, "", {}};
        if (match(TokenType::LBrace)) {
            block.children = parseBlock(parentIf);
            if (!match(TokenType::RBrace)) {
                throw std::runtime_error("Expected '}' at line " + std::to_string(peek().line));
            }
        } else {
            const Token& first = peek();
            const size_t firstLine = first.line;
            const bool lone = first.type == TokenType::Semicolon;
            block.children = parseBlock(parentIf, /*singleStatement=*/true);
            if (block.children.empty()) {
                if (lone) {
                    // `if (x);` and `while (x);` are C's classic slip: the ; ends the
                    // statement, and the braces below run either way.
                    throw std::runtime_error("A ';' alone cannot be the body here: it would end the statement, and "
                                             "what follows would run anyway. Write {} for a body that does nothing at line " +
                                             std::to_string(firstLine));
                }
                throw std::runtime_error("Expected '{' or a statement at line " + std::to_string(peek().line));
            }
        }
        return block;
    }

    AstNode parseLenExpr() {
        if (!match(TokenType::Identifier) || tokens_[pos_ - 1].value != "len") {
            throw std::runtime_error("Expected 'len' at line " + std::to_string(peek().line));
        }
        if (!match(TokenType::LParen)) {
            throw std::runtime_error("Expected '(' after len at line " + std::to_string(peek().line));
        }
        AstNode arg = parseValueExpr();
        if (!match(TokenType::RParen)) {
            throw std::runtime_error("Expected ')' in len(...) at line " + std::to_string(peek().line));
        }
        return {AstNode::Type::ExprLen, "", {arg}};
    }

    AstNode parseTrimExpr() {
        if (!match(TokenType::Identifier) || tokens_[pos_ - 1].value != "trim") {
            throw std::runtime_error("Expected 'trim' at line " + std::to_string(peek().line));
        }
        if (!match(TokenType::LParen)) {
            throw std::runtime_error("Expected '(' after trim at line " + std::to_string(peek().line));
        }
        AstNode arg = parseValueExpr();
        AstNode node{AstNode::Type::ExprTrim, "", {arg}};
        if (match(TokenType::Comma)) {
            node.children.push_back(parseValueExpr());
        }
        if (!match(TokenType::RParen)) {
            throw std::runtime_error("Expected ')' in trim(...) at line " + std::to_string(peek().line));
        }
        return node;
    }

    bool looksLikeQualifiedFnCall() const {
        size_t p = pos_;
        if (p < tokens_.size() && tokens_[p].type == TokenType::ColonColon) p++;
        if (p >= tokens_.size() || tokens_[p].type != TokenType::Identifier) return false;
        p++;
        bool qualified = (pos_ < tokens_.size() && tokens_[pos_].type == TokenType::ColonColon);
        while (p < tokens_.size() && tokens_[p].type == TokenType::ColonColon) {
            qualified = true;
            p++;
            if (p >= tokens_.size() || tokens_[p].type != TokenType::Identifier) return false;
            p++;
        }
        return qualified && p < tokens_.size() && tokens_[p].type == TokenType::LParen;
    }

    std::string parseCppQualifiedName() {
        std::string name;
        if (match(TokenType::ColonColon)) name = "::";
        const Token& first = peek();
        if (first.type != TokenType::Identifier) {
            throw std::runtime_error("Expected name after '::' at line " + std::to_string(first.line));
        }
        name += first.value;
        advance();
        while (match(TokenType::ColonColon)) {
            const Token& part = peek();
            if (part.type != TokenType::Identifier) {
                throw std::runtime_error("Expected name after '::' at line " + std::to_string(part.line));
            }
            name += "::";
            name += part.value;
            advance();
        }
        return name;
    }

    bool looksLikeStructLiteral() const {
        if (peek().type != TokenType::Identifier) return false;
        if (structNames_.count(peek().value) &&
            pos_ + 1 < tokens_.size() && tokens_[pos_ + 1].type == TokenType::LBrace) {
            return true;
        }
        // Box[int] { v: 3 }: a struct that names a type, with the type written out.
        if (structTypeParams_.count(peek().value) && pos_ + 1 < tokens_.size() &&
            tokens_[pos_ + 1].type == TokenType::LBracket) {
            int depth = 0;
            for (size_t i = pos_ + 1; i < tokens_.size(); i++) {
                const TokenType t = tokens_[i].type;
                if (t == TokenType::LBracket) depth++;
                else if (t == TokenType::RBracket && --depth == 0) {
                    return i + 1 < tokens_.size() && tokens_[i + 1].type == TokenType::LBrace;
                } else if (t == TokenType::Semicolon || t == TokenType::LBrace || t == TokenType::Eof) {
                    return false;
                }
            }
            return false;
        }
        if (!isFilePrefix(peek().value) || pos_ + 3 >= tokens_.size()) return false;
        return tokens_[pos_ + 1].type == TokenType::Dot &&
               tokens_[pos_ + 2].type == TokenType::Identifier &&
               tokens_[pos_ + 3].type == TokenType::LBrace &&
               structNames_.count(peek().value + "." + tokens_[pos_ + 2].value) != 0;
    }

    AstNode parseStructLiteral() {
        const Token& nameTok = peek();
        if (nameTok.type != TokenType::Identifier) {
            throw std::runtime_error("Expected struct name at line " + std::to_string(nameTok.line));
        }
        std::string sname = nameTok.value;
        size_t line = nameTok.line;
        advance();
        if (isFilePrefix(sname) && peek().type == TokenType::Dot) {
            advance();
            const Token& part = peek();
            if (part.type != TokenType::Identifier) {
                throw std::runtime_error("Expected a struct name after '" + sname + ".' at line " +
                                         std::to_string(part.line));
            }
            sname += "." + part.value;
            advance();
        }
        if (peek().type == TokenType::LBracket) {
            sname += parseTypeArgs();
        }
        if (!match(TokenType::LBrace)) {
            throw std::runtime_error("Expected '{' after struct name at line " + std::to_string(peek().line));
        }
        AstNode node{AstNode::Type::ExprStructLit, sname, {}};
        std::set<std::string> seen;
        std::string fieldKey = sname;
        size_t argAt = sname.find('[');
        if (argAt != std::string::npos) fieldKey = sname.substr(0, argAt);
        auto fieldsIt = structFieldNames_.find(fieldKey);
        while (peek().type != TokenType::RBrace) {
            if (peek().type == TokenType::Eof) {
                throw std::runtime_error("Unclosed struct literal starting at line " + std::to_string(line));
            }
            const Token& ftok = peek();
            if (ftok.type != TokenType::Identifier) {
                throw std::runtime_error("Expected field name in " + sname + " literal at line " + std::to_string(ftok.line));
            }
            std::string fname = ftok.value;
            if (fieldsIt != structFieldNames_.end() && !fieldsIt->second.count(fname)) {
                NexaSuggest near(fname);
                for (const std::string& f : fieldsIt->second) near.consider(f);
                throw std::runtime_error("Unknown field '" + fname + "'" + near.text() + " in " + sname + " at line " +
                                         std::to_string(ftok.line));
            }
            if (!seen.insert(fname).second) {
                throw std::runtime_error("Duplicate field '" + fname + "' in " + sname + " literal at line " + std::to_string(ftok.line));
            }
            advance();
            if (!match(TokenType::Colon)) {
                throw std::runtime_error("Expected ':' after field '" + fname + "' at line " + std::to_string(peek().line));
            }
            node.paramNames.push_back(std::move(fname));
            node.children.push_back(parseTernary());
            if (match(TokenType::Comma)) continue;
            break;
        }
        if (!match(TokenType::RBrace)) {
            throw std::runtime_error("Expected '}' after struct literal at line " + std::to_string(peek().line));
        }
        return node;
    }

    AstNode parseLambda() {
        size_t line = peek().line;
        if (!match(TokenType::Fn)) {
            throw std::runtime_error("Expected 'fn' at line " + std::to_string(line));
        }
        if (!match(TokenType::LParen)) {
            throw std::runtime_error("Expected '(' after fn at line " + std::to_string(peek().line));
        }
        std::vector<std::string> params;
        std::vector<std::string> types;
        unsigned untyped = 0;
        if (peek().type != TokenType::RParen) {
            for (;;) {
                const Token& p = peek();
                if (p.type != TokenType::Identifier) {
                    throw std::runtime_error("Expected parameter name at line " + std::to_string(p.line));
                }
                params.push_back(p.value);
                advance();
                std::string ptype = "int";
                if (match(TokenType::Colon)) {
                    ptype = parseTypeName();
                } else if (params.size() <= 32) {
                    untyped |= 1u << (params.size() - 1);
                }
                types.push_back(ptype);
                if (match(TokenType::Assign)) {
                    throw std::runtime_error("Lambda parameters cannot have defaults at line " + std::to_string(p.line));
                }
                if (!match(TokenType::Comma)) break;
            }
        }
        if (!match(TokenType::RParen)) {
            throw std::runtime_error("Expected ')' after lambda parameters at line " + std::to_string(peek().line));
        }
        std::string fnReturnType;
        if (match(TokenType::Colon)) {
            fnReturnType = parseTypeName();
        }
        if (!match(TokenType::LBrace)) {
            throw std::runtime_error("Expected '{' after lambda signature at line " + std::to_string(peek().line));
        }
        AstNode node{AstNode::Type::ExprLambda, "", {}};
        node.fnReturnType = std::move(fnReturnType);
        node.paramNames = std::move(params);
        node.paramTypes = std::move(types);
        node.lambdaUntyped = untyped;
        node.children = parseBlock();
        if (!match(TokenType::RBrace)) {
            throw std::runtime_error("Expected '}' after lambda body at line " + std::to_string(peek().line));
        }
        return node;
    }

    AstNode parsePostfixCalls(AstNode e) {
        while (peek().type == TokenType::LParen) {
            advance();
            AstNode call{AstNode::Type::ExprCall, "", {}};
            call.children.push_back(std::move(e));
            if (peek().type != TokenType::RParen) {
                for (;;) {
                    call.children.push_back(parseValueExpr());
                    if (!match(TokenType::Comma) || peek().type == TokenType::RParen) break;  // a trailing comma is fine
                }
            }
            if (!match(TokenType::RParen)) {
                throw std::runtime_error("Expected ')' after call at line " + std::to_string(peek().line));
            }
            e = std::move(call);
        }
        return applyIndexAndDotPostfix(std::move(e));
    }

    AstNode parseFnCallExpr() {
        std::string name;
        if (peek().type == TokenType::Identifier && isFilePrefix(peek().value) &&
            pos_ + 2 < tokens_.size() && tokens_[pos_ + 1].type == TokenType::Dot &&
            tokens_[pos_ + 2].type == TokenType::Identifier) {
            name = peek().value + "." + tokens_[pos_ + 2].value;
            advance();
            advance();
            advance();
        } else {
            name = parseCppQualifiedName();
        }
        if (!match(TokenType::LParen)) {
            throw std::runtime_error("Expected '(' at line " + std::to_string(peek().line));
        }
        std::vector<AstNode> args;
        if (peek().type != TokenType::RParen) {
            for (;;) {
                args.push_back(parseValueExpr());
                if (!match(TokenType::Comma) || peek().type == TokenType::RParen) break;  // a trailing comma is fine
            }
        }
        if (!match(TokenType::RParen)) {
            throw std::runtime_error("Expected ')' at line " + std::to_string(peek().line));
        }
        AstNode node{AstNode::Type::FnCall, name, {}};
        node.children = std::move(args);
        return node;
    }

    AstNode parseReturn() {
        size_t line = peek().line;
        if (!match(TokenType::Return)) {
            throw std::runtime_error("Expected 'return' at line " + std::to_string(line));
        }
        if (match(TokenType::Semicolon)) {
            return {AstNode::Type::Return, "", {}};
        }
        AstNode expr = parseValueExpr();
        if (!match(TokenType::Semicolon)) {
            throw std::runtime_error("Expected ';' after return at line " + std::to_string(peek().line));
        }
        AstNode node{AstNode::Type::Return, "", {}};
        node.children.push_back(expr);
        return node;
    }

    AstNode parseBreak() {
        if (!match(TokenType::Break)) {
            throw std::runtime_error("Expected 'break' at line " + std::to_string(peek().line));
        }
        if (!match(TokenType::Semicolon)) {
            throw std::runtime_error("Expected ';' after break at line " + std::to_string(peek().line));
        }
        return {AstNode::Type::Break, "", {}};
    }

    AstNode parseContinue() {
        if (!match(TokenType::Continue)) {
            throw std::runtime_error("Expected 'continue' at line " + std::to_string(peek().line));
        }
        if (!match(TokenType::Semicolon)) {
            throw std::runtime_error("Expected ';' after continue at line " + std::to_string(peek().line));
        }
        return {AstNode::Type::Continue, "", {}};
    }

    // defer <statement>  or  defer { ... }
    // The statement runs when the enclosing block exits -- however it exits:
    // the end of the block, an early return, a break or continue, or a thrown
    // error. Several in one block run last-written-first. It is emitted as a
    // guard object whose destructor runs the body, so C++ handles every exit.
    AstNode parseDefer() {
        size_t line = peek().line;
        if (!match(TokenType::Defer)) {
            throw std::runtime_error("Expected 'defer' at line " + std::to_string(line));
        }
        if (peek().type == TokenType::Semicolon) {
            throw std::runtime_error("defer needs something to run: defer file.close(f); at line " +
                                     std::to_string(line));
        }
        AstNode node{AstNode::Type::Defer, "", {}};
        node.line = line;
        node.children.push_back(parseBody());  // a Block: braced, or one statement
        return node;
    }

    AstNode parseGoto() {
        if (!match(TokenType::Goto)) {
            throw std::runtime_error("Expected 'goto' at line " + std::to_string(peek().line));
        }
        const Token& nameTok = peek();
        if (nameTok.type != TokenType::Identifier) {
            throw std::runtime_error("Expected label name after 'goto' at line " + std::to_string(nameTok.line));
        }
        std::string label = nameTok.value;
        advance();
        if (!match(TokenType::Semicolon)) {
            throw std::runtime_error("Expected ';' after goto " + label + " at line " + std::to_string(peek().line));
        }
        return {AstNode::Type::Goto, label, {}};
    }

    // A label definition:  name:
    AstNode parseLabel() {
        const Token& nameTok = peek();
        std::string label = nameTok.value;
        advance();  // identifier
        if (!match(TokenType::Colon)) {
            throw std::runtime_error("Expected ':' after label " + label + " at line " + std::to_string(peek().line));
        }
        return {AstNode::Type::Label, label, {}};
    }

    AstNode parseTryCatch() {
        size_t line = peek().line;
        if (!match(TokenType::Try)) {
            throw std::runtime_error("Expected 'try' at line " + std::to_string(line));
        }
        if (!match(TokenType::LBrace)) {
            throw std::runtime_error("Expected '{' after try at line " + std::to_string(peek().line));
        }
        AstNode tryBlock{AstNode::Type::Block, "", {}};
        tryBlock.children = parseBlock();
        if (!match(TokenType::RBrace)) {
            throw std::runtime_error("Expected '}' after try block at line " + std::to_string(peek().line));
        }
        if (!match(TokenType::Catch)) {
            throw std::runtime_error("Expected 'catch' after try at line " + std::to_string(peek().line));
        }
        std::string catchBinding;
        if (peek().type == TokenType::LParen) {
            advance();
            const Token& bindTok = peek();
            if (bindTok.type != TokenType::Identifier) {
                throw std::runtime_error("Expected catch variable name at line " + std::to_string(bindTok.line));
            }
            catchBinding = bindTok.value;
            advance();
            if (!match(TokenType::RParen)) {
                throw std::runtime_error("Expected ')' after catch variable at line " + std::to_string(peek().line));
            }
        }
        if (!match(TokenType::LBrace)) {
            throw std::runtime_error("Expected '{' after catch at line " + std::to_string(peek().line));
        }
        AstNode catchBlock{AstNode::Type::Block, "", {}};
        catchBlock.children = parseBlock();
        if (!match(TokenType::RBrace)) {
            throw std::runtime_error("Expected '}' after catch block at line " + std::to_string(peek().line));
        }
        AstNode node{AstNode::Type::TryCatch, catchBinding, {}};
        node.children.push_back(std::move(tryBlock));
        node.children.push_back(std::move(catchBlock));
        return node;
    }

    AstNode parseThrowStmt() {
        size_t line = peek().line;
        if (!match(TokenType::Throw)) {
            throw std::runtime_error("Expected 'throw' at line " + std::to_string(line));
        }
        AstNode expr = parseValueExpr();
        if (!match(TokenType::Semicolon)) {
            throw std::runtime_error("Expected ';' after throw at line " + std::to_string(peek().line));
        }
        AstNode node{AstNode::Type::Throw, "", {}};
        node.children.push_back(std::move(expr));
        return node;
    }

    AstNode parseIncDec() {
        const Token& nameTok = peek();
        advance();
        std::string name = nameTok.value;
        bool isInc = match(TokenType::PlusPlus);
        if (!isInc && !match(TokenType::MinusMinus)) {
            throw std::runtime_error("Expected '++' or '--' at line " + std::to_string(peek().line));
        }
        if (!match(TokenType::Semicolon)) {
            throw std::runtime_error("Expected ';' after " + std::string(isInc ? "++" : "--") + " at line " + std::to_string(peek().line));
        }
        return {isInc ? AstNode::Type::IncPost : AstNode::Type::DecPost, name, {}};
    }

    AstNode parseFnCall() {
        const size_t line = peek().line;
        AstNode node = parseFnCallExpr();
        // check(n)?; -- a call whose Result is wanted only for its error.
        if (peek().type == TokenType::Question && pos_ + 1 < tokens_.size() &&
            questionIsTry()) {
            stampSourceLoc(node, line);
            while (peek().type == TokenType::Question && pos_ + 1 < tokens_.size() &&
                   questionIsTry()) {
                const size_t qline = peek().line;
                advance();
                AstNode t{AstNode::Type::ExprTry, "", {std::move(node)}};
                t.line = qline;
                node = applyIndexAndDotPostfix(std::move(t));
            }
        }
        if (!match(TokenType::Semicolon)) {
            throw std::runtime_error("Expected ';' at line " + std::to_string(peek().line));
        }
        return node;
    }

    AstNode parseIndexedAssignment() {
        const size_t start = pos_;
        const Token& nameTok = peek();
        if (nameTok.type != TokenType::Identifier) {
            throw std::runtime_error("Expected array name at line " + std::to_string(nameTok.line));
        }
        advance();
        std::string name = nameTok.value;
        std::vector<AstNode> indices;
        do {
            if (!match(TokenType::LBracket)) {
                throw std::runtime_error("Expected '[' at line " + std::to_string(peek().line));
            }
            if (peek().type == TokenType::Colon) {
                throw std::runtime_error("Cannot assign to a slice xs[a:b] at line " + std::to_string(peek().line));
            }
            AstNode idx = parseValueExpr();
            if (peek().type == TokenType::Colon) {
                throw std::runtime_error("Cannot assign to a slice xs[a:b] at line " + std::to_string(peek().line));
            }
            if (!match(TokenType::RBracket)) {
                throw std::runtime_error("Expected ']' at line " + std::to_string(peek().line));
            }
            indices.push_back(std::move(idx));
        } while (peek().type == TokenType::LBracket);
        if (peek().type == TokenType::Dot || peek().type == TokenType::Arrow) {
            AstNode cur{AstNode::Type::ExprVarRef, name, {}};
            for (AstNode& idx : indices) {
                AstNode indexed{AstNode::Type::ExprArrayIndex, "", {}};
                indexed.children.push_back(std::move(cur));
                indexed.children.push_back(std::move(idx));
                cur = std::move(indexed);
            }
            while (peek().type == TokenType::Dot || peek().type == TokenType::Arrow) {
                bool arrow = peek().type == TokenType::Arrow;
                advance();
                const Token& ftok = peek();
                if (ftok.type != TokenType::Identifier) {
                    throw std::runtime_error(std::string("Expected field name after '") + (arrow ? "->" : ".") +
                        "' at line " + std::to_string(ftok.line));
                }
                advance();
                AstNode mem{AstNode::Type::ExprMember, ftok.value, {std::move(cur)}};
                mem.isArrowMember = arrow;
                cur = std::move(mem);
            }
            // m["a"].cells.push(c), xs[0].items[1] = v: the statement goes on
            // past the field, so read all of it as an expression
            if (peek().type == TokenType::LParen || peek().type == TokenType::LBracket) {
                pos_ = start;
                return parseExprStatement();
            }
            std::string op = "=";
            if (match(TokenType::Assign)) op = "=";
            else if (match(TokenType::PlusAssign)) op = "+=";
            else if (match(TokenType::MinusAssign)) op = "-=";
            else if (match(TokenType::StarAssign)) op = "*=";
            else if (match(TokenType::SlashAssign)) op = "/=";
            else if (match(TokenType::PercentAssign)) op = "%=";
            else if (match(TokenType::BitAndAssign)) op = "&=";
            else if (match(TokenType::BitOrAssign)) op = "|=";
            else if (match(TokenType::BitXorAssign)) op = "^=";
            else if (match(TokenType::ShlAssign)) op = "<<=";
            else if (match(TokenType::ShrAssign)) op = ">>=";
            else if (peek().type == TokenType::PlusPlus || peek().type == TokenType::MinusMinus) {
                op = peek().type == TokenType::PlusPlus ? "++" : "--";
                advance();
            }
            else {
                throw std::runtime_error("Expected '=' or compound assignment at line " + std::to_string(peek().line));
            }
            AstNode expr = incDecOrValue(op);
            if (!match(TokenType::Semicolon)) {
                throw std::runtime_error("Expected ';' at line " + std::to_string(peek().line));
            }
            return {AstNode::Type::AssnMember, op, {std::move(cur), std::move(expr)}};
        }
        std::string idxOp = "=";
        if (match(TokenType::Assign)) idxOp = "=";
        else if (match(TokenType::PlusAssign)) idxOp = "+=";
        else if (match(TokenType::MinusAssign)) idxOp = "-=";
        else if (match(TokenType::StarAssign)) idxOp = "*=";
        else if (match(TokenType::SlashAssign)) idxOp = "/=";
        else if (match(TokenType::PercentAssign)) idxOp = "%=";
        else if (match(TokenType::BitAndAssign)) idxOp = "&=";
        else if (match(TokenType::BitOrAssign)) idxOp = "|=";
        else if (match(TokenType::BitXorAssign)) idxOp = "^=";
        else if (match(TokenType::ShlAssign)) idxOp = "<<=";
        else if (match(TokenType::ShrAssign)) idxOp = ">>=";
        else if (peek().type == TokenType::PlusPlus || peek().type == TokenType::MinusMinus) {
            idxOp = peek().type == TokenType::PlusPlus ? "++" : "--";
            advance();
        }
        else {
            throw std::runtime_error("Expected '=' or compound assignment at line " + std::to_string(peek().line));
        }
        AstNode expr = incDecOrValue(idxOp);
        if (!match(TokenType::Semicolon)) {
            throw std::runtime_error("Expected ';' at line " + std::to_string(peek().line));
        }
        AstNode node{AstNode::Type::AssnIndex, name, {}};
        node.initValue = idxOp;
        node.children = std::move(indices);
        node.children.push_back(std::move(expr));
        return node;
    }

    // *p = expr;  *p += n;  etc.
    AstNode parseDerefAssignment() {
        size_t line = peek().line;
        if (!match(TokenType::Star)) {
            throw std::runtime_error("Expected '*' for pointer assignment at line " + std::to_string(line));
        }
        AstNode ptrExpr = parseUnary();
        std::string op = "=";
        if (match(TokenType::Assign)) op = "=";
        else if (match(TokenType::PlusAssign)) op = "+=";
        else if (match(TokenType::MinusAssign)) op = "-=";
        else if (match(TokenType::StarAssign)) op = "*=";
        else if (match(TokenType::SlashAssign)) op = "/=";
        else if (match(TokenType::PercentAssign)) op = "%=";
        else if (match(TokenType::BitAndAssign)) op = "&=";
        else if (match(TokenType::BitOrAssign)) op = "|=";
        else if (match(TokenType::BitXorAssign)) op = "^=";
        else if (match(TokenType::ShlAssign)) op = "<<=";
        else if (match(TokenType::ShrAssign)) op = ">>=";
        else {
            throw std::runtime_error("Expected '=' after *ptr at line " + std::to_string(peek().line));
        }
        AstNode rhs = parseValueExpr();
        if (!match(TokenType::Semicolon)) {
            throw std::runtime_error("Expected ';' after pointer assignment at line " + std::to_string(peek().line));
        }
        return {AstNode::Type::AssnDeref, op, {std::move(ptrExpr), std::move(rhs)}};
    }

    AstNode parseAssignment() {
        size_t line = peek().line;
        const Token& nameTok = peek();
        if (nameTok.type != TokenType::Identifier) {
            throw std::runtime_error("Expected variable name at line " + std::to_string(line));
        }
        advance();
        std::string name = nameTok.value;
        if (isFilePrefix(name) && peek().type == TokenType::Dot) {
            advance();
            const Token& part = peek();
            if (part.type != TokenType::Identifier) {
                throw std::runtime_error("Expected a name after '" + name + ".' at line " + std::to_string(part.line));
            }
            name += ".";
            name += part.value;
            advance();
        }
        AstNode::Type assnType = AstNode::Type::Assignment;
        if (match(TokenType::Assign)) {
            assnType = AstNode::Type::Assignment;
        } else if (match(TokenType::PlusAssign)) {
            assnType = AstNode::Type::AssnAdd;
        } else if (match(TokenType::MinusAssign)) {
            assnType = AstNode::Type::AssnSub;
        } else if (match(TokenType::StarAssign)) {
            assnType = AstNode::Type::AssnMul;
        } else if (match(TokenType::SlashAssign)) {
            assnType = AstNode::Type::AssnDiv;
        } else if (match(TokenType::PercentAssign)) {
            assnType = AstNode::Type::AssnMod;
        } else if (match(TokenType::BitAndAssign)) {
            assnType = AstNode::Type::AssnBitAnd;
        } else if (match(TokenType::BitOrAssign)) {
            assnType = AstNode::Type::AssnBitOr;
        } else if (match(TokenType::BitXorAssign)) {
            assnType = AstNode::Type::AssnBitXor;
        } else if (match(TokenType::ShlAssign)) {
            assnType = AstNode::Type::AssnShl;
        } else if (match(TokenType::ShrAssign)) {
            assnType = AstNode::Type::AssnShr;
        } else if (name.find('.') != std::string::npos &&
                   (peek().type == TokenType::PlusPlus || peek().type == TokenType::MinusMinus)) {
            bool isInc = match(TokenType::PlusPlus);
            if (!isInc) match(TokenType::MinusMinus);
            if (!match(TokenType::Semicolon)) {
                throw std::runtime_error("Expected ';' after " + std::string(isInc ? "++" : "--") + " at line " +
                                         std::to_string(peek().line));
            }
            return {isInc ? AstNode::Type::IncPost : AstNode::Type::DecPost, name, {}};
        } else {
            throw std::runtime_error("Expected '=', compound assignment (e.g. '+=', '&=', '<<=') at line " + std::to_string(peek().line));
        }
        AstNode expr = parseValueExpr();
        if (!match(TokenType::Semicolon)) {
            throw std::runtime_error("Expected ';' at line " + std::to_string(peek().line));
        }
        AstNode node{assnType, name, {}};
        node.children.push_back(expr);
        return node;
    }

    // Relational level: < <= > >=, left-associative, chains freely.
    AstNode parseRelational() {
        AstNode left = parseExpression();
        while (true) {
            if (match(TokenType::Less)) {
                left = AstNode{AstNode::Type::CondLt, "", {std::move(left), parseExpression()}};
            } else if (match(TokenType::LessEq)) {
                left = AstNode{AstNode::Type::CondLe, "", {std::move(left), parseExpression()}};
            } else if (match(TokenType::Greater)) {
                left = AstNode{AstNode::Type::CondGt, "", {std::move(left), parseExpression()}};
            } else if (match(TokenType::GreaterEq)) {
                left = AstNode{AstNode::Type::CondGe, "", {std::move(left), parseExpression()}};
            } else {
                break;
            }
        }
        return left;
    }

    // Equality level: == !=, looser than relational, so a > b == c < d
    // parses as (a > b) == (c < d).
    AstNode parseCondition() {
        AstNode left = parseRelational();
        while (true) {
            if (match(TokenType::Equals)) {
                left = AstNode{AstNode::Type::CondEq, "", {std::move(left), parseRelational()}};
            } else if (match(TokenType::NotEquals)) {
                left = AstNode{AstNode::Type::CondNe, "", {std::move(left), parseRelational()}};
            } else if (peek().type == TokenType::Identifier && peek().value == "in") {
                // x in [a, b, c] -- true when x equals any of them. Written out
                // by hand this is x == a || x == b || x == c, which names x once
                // per value; here it is named once and read once, so a call on
                // the left happens a single time.
                //
                // "in" is the word the loops already use (for (x in xs)), and
                // the loop header takes its own path through the parser before
                // any expression is parsed, so the two do not meet.
                const size_t inLine = peek().line;
                advance();
                if (!match(TokenType::LBracket)) {
                    // Not a list, so it is a collection the program already
                    // holds: a slice, a map, or a string. That is what
                    // coll.contains(x) means, and the transpiler is where the
                    // receiver's type is known, so this becomes exactly that
                    // call and inherits its checking and its emission.
                    AstNode coll = parseRelational();
                    AstNode call{AstNode::Type::StrMethod, "contains",
                                 {std::move(coll), std::move(left)}};
                    // So an error about the receiver can quote what was
                    // actually written, rather than the call this became.
                    call.declType = "__from_in";
                    left = std::move(call);
                    continue;
                }
                AstNode n{AstNode::Type::CondIn, "", {std::move(left)}};
                if (peek().type == TokenType::RBracket) {
                    throw std::runtime_error("'in' needs at least one value to match: x in [] could never "
                                             "be true, at line " + std::to_string(inLine));
                }
                n.children.push_back(parseValueExpr());
                while (match(TokenType::Comma)) {
                    if (peek().type == TokenType::RBracket) break;  // a trailing comma is fine
                    n.children.push_back(parseValueExpr());
                }
                if (!match(TokenType::RBracket)) {
                    throw std::runtime_error("Expected ']' to close the list after 'in' at line " +
                                             std::to_string(peek().line));
                }
                left = std::move(n);
            } else {
                break;
            }
        }
        return left;
    }

    // Text on its own as a condition is always the same answer, so it is
    // never what someone meant to write. It turns up one way: reaching for a
    // shorthand that does not exist, and writing
    //
    //     if (backend() == "opengl" || "vulkan")
    //
    // which reads as "or vulkan" and means "or true" -- the if is taken
    // whatever backend() said. Caught here, with the two ways to say it.
    void rejectLiteralCondition(const AstNode& side, const char* op, size_t line) {
        if (side.type != AstNode::Type::ExprStringLiteral) return;
        throw std::runtime_error(std::string("text on its own cannot be a condition: '") + op +
            " \"" + side.value + "\"' is always true, so the test would pass whatever the other "
            "side said. Write x in [a, \"" + side.value + "\"] to match any of several values, or "
            "spell the comparison out: x == a " + op + " x == \"" + side.value + "\" at line " +
            std::to_string(line));
    }

    AstNode parseLogicalOr() {
        AstNode left = parseLogicalAnd();
        while (match(TokenType::Or)) {
            const size_t line = tokens_[pos_ - 1].line;
            AstNode right = parseLogicalAnd();
            rejectLiteralCondition(right, "||", line);
            rejectLiteralCondition(left, "||", line);
            AstNode n{AstNode::Type::CondOr, "", {left, right}};
            left = n;
        }
        return left;
    }

    AstNode parseTernary() {
        AstNode cond = parseLogicalOr();
        if (!match(TokenType::Question)) return cond;
        AstNode thenExpr = parseTernary();
        if (!match(TokenType::Colon)) {
            throw std::runtime_error("Expected ':' in ternary expression at line " + std::to_string(peek().line));
        }
        AstNode elseExpr = parseTernary();
        return {AstNode::Type::ExprTernary, "", {std::move(cond), std::move(thenExpr), std::move(elseExpr)}};
    }

    AstNode parseLogicalAnd() {
        AstNode left = parseLogicalNot();
        while (match(TokenType::And)) {
            const size_t line = tokens_[pos_ - 1].line;
            AstNode right = parseLogicalNot();
            rejectLiteralCondition(right, "&&", line);
            rejectLiteralCondition(left, "&&", line);
            AstNode n{AstNode::Type::CondAnd, "", {left, right}};
            left = n;
        }
        return left;
    }

    AstNode parseLogicalNot() {
        if (match(TokenType::Not)) {
            AstNode inner = parseLogicalNot();
            return {AstNode::Type::CondNot, "", {inner}};
        }
        // '(' is handled deeper down in parsePrimary so that arithmetic operators
        // following a parenthesized sub-expression continue to work
        // (e.g. (a + b) / 2 inside a let initializer).
        return parseCondition();
    }

    AstNode parseIf() {
        size_t line = peek().line;
        if (!match(TokenType::If)) {
            throw std::runtime_error("Expected 'if' at line " + std::to_string(line));
        }
        if (!match(TokenType::LParen)) {
            throw std::runtime_error("Expected '(' after 'if' — write if (condition) { at line " +
                                     std::to_string(peek().line));
        }
        AstNode cond = parseTernary();
        if (!match(TokenType::RParen)) {
            throw std::runtime_error("Expected ')' at line " + std::to_string(peek().line));
        }
        AstNode thenBlock{AstNode::Type::Block, "", {}};
        AstNode ifNode{AstNode::Type::IfElse, "", {cond, thenBlock}};
        ifNode.children[1] = parseBody(&ifNode);
        if (match(TokenType::Else)) {
            if (peek().type == TokenType::If) {
                AstNode elseIfPart = parseIf();
                ifNode.children.push_back(elseIfPart);
            } else {
                ifNode.children.push_back(parseBody());
            }
        }
        return ifNode;
    }

    AstNode parseSwitch() {
        size_t line = peek().line;
        if (!match(TokenType::Switch)) {
            throw std::runtime_error("Expected 'switch' at line " + std::to_string(line));
        }
        if (!match(TokenType::LParen)) {
            throw std::runtime_error("Expected '(' after switch at line " + std::to_string(peek().line));
        }
        AstNode expr = parseValueExpr();
        if (!match(TokenType::RParen)) {
            throw std::runtime_error("Expected ')' at line " + std::to_string(peek().line));
        }
        if (!match(TokenType::LBrace)) {
            throw std::runtime_error("Expected '{' at line " + std::to_string(peek().line));
        }
        AstNode switchNode{AstNode::Type::Switch, "", {expr}};
        bool hasDefault = false;
        bool hasIntCase = false;
        bool hasStringCase = false;
        bool hasEnumCase = false;
        while (pos_ < tokens_.size() && peek().type != TokenType::RBrace) {
            if (match(TokenType::Case)) {
                const Token& valTok = peek();
                AstNode caseNode{AstNode::Type::SwitchCase, "", {}};
                if (valTok.type == TokenType::Number) {
                    caseNode.value = valTok.value;
                    hasIntCase = true;
                    advance();
                } else if (valTok.type == TokenType::String) {
                    caseNode.initValue = valTok.value;
                    caseNode.caseIsString = true;
                    hasStringCase = true;
                    advance();
                } else if (valTok.type == TokenType::Identifier) {
                    AstNode fac = parseFactor();
                    if (fac.type != AstNode::Type::ExprMember || fac.children.empty() ||
                        fac.children[0].type != AstNode::Type::ExprVarRef) {
                        throw std::runtime_error("case value must be an integer, string literal, or Enum.variant at line " + std::to_string(valTok.line));
                    }
                    caseNode.caseIsEnum = true;
                    caseNode.value = fac.children[0].value;
                    caseNode.initValue = fac.value;
                    hasEnumCase = true;
                } else if (valTok.type == TokenType::Default) {
                    if (hasDefault) {
                        throw std::runtime_error("Duplicate default at line " + std::to_string(valTok.line));
                    }
                    hasDefault = true;
                    advance();
                    if (!match(TokenType::Colon)) {
                        throw std::runtime_error("Expected ':' after case default at line " + std::to_string(peek().line));
                    }
                    AstNode defaultNode{AstNode::Type::SwitchCase, "default", {}};
                    defaultNode.children = parseSwitchBody();
                    switchNode.children.push_back(defaultNode);
                    continue;
                } else {
                    throw std::runtime_error("case value must be an integer or string literal at line " + std::to_string(valTok.line));
                }
                if (!match(TokenType::Colon)) {
                    throw std::runtime_error("Expected ':' after case value at line " + std::to_string(peek().line));
                }
                caseNode.children = parseSwitchBody();
                switchNode.children.push_back(caseNode);
            } else if (match(TokenType::Default)) {
                if (hasDefault) {
                    throw std::runtime_error("Duplicate default at line " + std::to_string(peek().line));
                }
                hasDefault = true;
                if (!match(TokenType::Colon)) {
                    throw std::runtime_error("Expected ':' after default at line " + std::to_string(peek().line));
                }
                AstNode defaultNode{AstNode::Type::SwitchCase, "default", {}};
                defaultNode.children = parseSwitchBody();
                switchNode.children.push_back(defaultNode);
            } else {
                throw std::runtime_error("Expected 'case' or 'default' at line " + std::to_string(peek().line));
            }
        }
        if (!match(TokenType::RBrace)) {
            throw std::runtime_error("Expected '}' at line " + std::to_string(peek().line));
        }
        if (hasIntCase && hasStringCase) {
            throw std::runtime_error("switch cannot mix int and string cases at line " + std::to_string(line));
        }
        if (hasEnumCase && (hasIntCase || hasStringCase)) {
            throw std::runtime_error("switch cannot mix enum cases with int or string cases at line " + std::to_string(line));
        }
        return switchNode;
    }

    AstNode parseMatch() {
        size_t line = peek().line;
        if (!match(TokenType::Match)) {
            throw std::runtime_error("Expected 'match' at line " + std::to_string(line));
        }
        if (!match(TokenType::LParen)) {
            throw std::runtime_error("Expected '(' after match at line " + std::to_string(peek().line));
        }
        AstNode expr = parseValueExpr();
        if (!match(TokenType::RParen)) {
            throw std::runtime_error("Expected ')' at line " + std::to_string(peek().line));
        }
        if (!match(TokenType::LBrace)) {
            throw std::runtime_error("Expected '{' at line " + std::to_string(peek().line));
        }
        AstNode matchNode{AstNode::Type::MatchExpr, "", {expr}};
        while (pos_ < tokens_.size() && peek().type != TokenType::RBrace) {
            AstNode arm{AstNode::Type::MatchArm, "", {}};
            parseMatchPattern(arm);
            if (!match(TokenType::FatArrow)) {
                throw std::runtime_error("Expected '=>' in match arm at line " + std::to_string(peek().line));
            }
            if (peek().type != TokenType::LBrace) {
                // Pattern => one statement: Some(v) => io.println(v), -- it ends at the ','
                // or ';' after it, or at the match's '}', and reads as if it were in { }.
                size_t end = pos_;
                int depth = 0;
                for (; end < tokens_.size(); end++) {
                    const TokenType t = tokens_[end].type;
                    if (t == TokenType::LParen || t == TokenType::LBracket || t == TokenType::LBrace) {
                        depth++;
                    } else if (t == TokenType::RParen || t == TokenType::RBracket || t == TokenType::RBrace) {
                        if (depth == 0) break;
                        depth--;
                    } else if (depth == 0 && (t == TokenType::Comma || t == TokenType::Semicolon || t == TokenType::Eof)) {
                        break;
                    }
                }
                if (end >= tokens_.size() || tokens_[end].type == TokenType::Eof ||
                    tokens_[end].type == TokenType::RParen || tokens_[end].type == TokenType::RBracket) {
                    throw std::runtime_error("Expected '{' or a statement after '=>' in match arm at line " +
                                             std::to_string(peek().line));
                }
                if (tokens_[end].type == TokenType::Comma) {
                    tokens_[end].type = TokenType::Semicolon;
                    tokens_[end].value = ";";
                } else if (tokens_[end].type == TokenType::RBrace) {
                    tokens_.insert(tokens_.begin() + static_cast<std::ptrdiff_t>(end),
                                   Token{TokenType::Semicolon, ";", tokens_[end].line});
                }
                arm.children = parseBody().children;
                matchNode.children.push_back(arm);
                continue;
            }
            advance();  // '{'
            arm.children = parseSwitchBody();
            if (!match(TokenType::RBrace)) {
                throw std::runtime_error("Expected '}' at end of match arm at line " + std::to_string(peek().line));
            }
            matchNode.children.push_back(arm);
        }
        if (!match(TokenType::RBrace)) {
            throw std::runtime_error("Expected '}' at end of match at line " + std::to_string(peek().line));
        }
        return matchNode;
    }

    // match used as a value: let area = match (s) { Shape.Circle { r } => r * r, _ => 0.0 };
    // Each arm is Pattern => expr, the arms separated by commas (a trailing one is fine).
    AstNode parseMatchValue() {
        size_t line = peek().line;
        if (!match(TokenType::Match)) {
            throw std::runtime_error("Expected 'match' at line " + std::to_string(line));
        }
        if (!match(TokenType::LParen)) {
            throw std::runtime_error("Expected '(' after match at line " + std::to_string(peek().line));
        }
        AstNode expr = parseValueExpr();
        if (!match(TokenType::RParen)) {
            throw std::runtime_error("Expected ')' at line " + std::to_string(peek().line));
        }
        if (!match(TokenType::LBrace)) {
            throw std::runtime_error("Expected '{' at line " + std::to_string(peek().line));
        }
        AstNode matchNode{AstNode::Type::ExprMatch, "", {expr}};
        stampSourceLoc(matchNode, line);
        while (pos_ < tokens_.size() && peek().type != TokenType::RBrace) {
            AstNode arm{AstNode::Type::MatchArm, "", {}};
            parseMatchPattern(arm);
            if (!match(TokenType::FatArrow)) {
                throw std::runtime_error("Expected '=>' in match arm at line " + std::to_string(peek().line));
            }
            if (peek().type == TokenType::LBrace) {
                throw std::runtime_error("a match that gives a value takes one value per arm (Shape.Circle { r } => r * r), "
                    "not a { block }; to run statements in an arm, write the match as a statement, at line " +
                    std::to_string(peek().line));
            }
            if (peek().type == TokenType::Throw) {
                // None => throw "no value": the arm gives nothing, it leaves with an error.
                const size_t tl = peek().line;
                advance();
                AstNode thrown{AstNode::Type::Throw, "", {}};
                thrown.children.push_back(parseValueExpr());
                stampSourceLoc(thrown, tl);
                arm.children.push_back(std::move(thrown));
            } else {
                arm.children.push_back(parseValueExpr());
            }
            matchNode.children.push_back(arm);
            if (!match(TokenType::Comma)) break;
        }
        if (!match(TokenType::RBrace)) {
            throw std::runtime_error("Expected ',' or '}' after a match arm's value at line " + std::to_string(peek().line));
        }
        if (matchNode.children.size() < 2) {
            throw std::runtime_error("a match that gives a value needs at least one arm at line " + std::to_string(line));
        }
        return matchNode;
    }

    // The left side of a match arm, then its optional guard:
    //   _                          anything
    //   Enum.Variant               that variant; Enum.Variant { f1, f2 } takes its fields apart
    //   Ok / Err                   a Result; Ok { v } names its value, Err { e } its error text
    //   Some / None                an Option; Some { v } names its value
    //   1 | 2,  'a',  "yes",  true  those values (an int, char, string or bool match)
    //   ... if cond                the arm only when cond holds too
    void parseMatchPattern(AstNode& arm) {
        const size_t line = peek().line;
        auto literal = [&](AstNode& out, std::string& shown) -> bool {
            bool neg = false;
            if (peek().type == TokenType::Minus && pos_ + 1 < tokens_.size() &&
                (tokens_[pos_ + 1].type == TokenType::Number || tokens_[pos_ + 1].type == TokenType::Float)) {
                advance();
                neg = true;
            }
            const Token& t = peek();
            if (t.type == TokenType::Float) {
                throw std::runtime_error("a float cannot be a match pattern: a float that prints as 0.3 may not equal 0.3, "
                    "so compare it with if, at line " + std::to_string(t.line));
            }
            if (t.type == TokenType::Number) {
                out = {AstNode::Type::ExprIntLiteral, t.value, {}};
                shown = (neg ? "-" : "") + t.value;
                if (neg) {
                    AstNode zero{AstNode::Type::ExprIntLiteral, "0", {}};
                    zero.initValue = "unary-minus";
                    out = {AstNode::Type::ExprSub, "", {std::move(zero), std::move(out)}};
                }
            } else if (neg) {
                return false;
            } else if (t.type == TokenType::Char) {
                out = {AstNode::Type::ExprCharLiteral, t.value, {}};
                shown = "'" + t.value + "'";
            } else if (t.type == TokenType::String) {
                out = {AstNode::Type::ExprStringLiteral, t.value, {}};
                shown = "\"" + t.value + "\"";
            } else if (t.type == TokenType::True || t.type == TokenType::False) {
                out = {AstNode::Type::ExprBoolLiteral, t.type == TokenType::True ? "true" : "false", {}};
                shown = out.value;
            } else {
                return false;
            }
            advance();
            return true;
        };
        // One name in braces: Ok { v }, Err { e }. The one-value arms -- Some, Ok, Err --
        // also take it in parentheses, the way the value is made: Some(v) =>.
        auto bindings = [&](bool parens = false) {
            const bool paren = parens && peek().type == TokenType::LParen;
            if (peek().type != TokenType::LBrace && !paren) return;
            const TokenType close = paren ? TokenType::RParen : TokenType::RBrace;
            advance();
            while (pos_ < tokens_.size() && peek().type != close) {
                if (peek().type != TokenType::Identifier) {
                    throw std::runtime_error("Expected field name in match arm at line " + std::to_string(peek().line));
                }
                arm.paramNames.push_back(peek().value);
                advance();
                if (peek().type == TokenType::Comma) advance();
            }
            if (paren && arm.paramNames.size() != 1) {
                const std::string who = arm.initValue.empty() ? arm.value : arm.initValue;
                throw std::runtime_error(who + "(v) takes one name, for the value it holds, at line " +
                                         std::to_string(peek().line));
            }
            if (!match(close)) {
                throw std::runtime_error(std::string("Expected '") + (paren ? ")" : "}") +
                                         "' after match arm fields at line " + std::to_string(peek().line));
            }
        };
        // A value, or a range of ints or chars: 1..9 and 'a'..'z' take both ends; 10.. is
        // 10 and up, ..-1 is -1 and below.
        auto rangeEnd = [&](const AstNode& l, const std::string& s) {
            if (l.type == AstNode::Type::ExprStringLiteral || l.type == AstNode::Type::ExprBoolLiteral) {
                throw std::runtime_error("a range in a match arm is of ints or chars, as in 1..9 or 'a'..'z', and " + s +
                    " is neither, at line " + std::to_string(line));
            }
        };
        auto part = [&](AstNode& out, std::string& shown) -> bool {
            if (match(TokenType::DotDot)) {
                AstNode hi;
                std::string hs;
                if (!literal(hi, hs)) {
                    throw std::runtime_error("Expected a value after '..' in match arm (..9 takes 9 and below) at line " +
                        std::to_string(peek().line));
                }
                rangeEnd(hi, hs);
                out = {AstNode::Type::MatchRange, "", {std::move(hi)}};
                out.initValue = "hi";
                shown = ".." + hs;
                return true;
            }
            if (!literal(out, shown)) return false;
            if (!match(TokenType::DotDot)) return true;
            rangeEnd(out, shown);
            AstNode lo = std::move(out), hi;
            std::string hs;
            if (literal(hi, hs)) {
                rangeEnd(hi, hs);
                if ((lo.type == AstNode::Type::ExprCharLiteral) != (hi.type == AstNode::Type::ExprCharLiteral)) {
                    throw std::runtime_error("a range's two ends are both ints or both chars, and " + shown + ".." + hs +
                        " mixes them, at line " + std::to_string(line));
                }
                out = {AstNode::Type::MatchRange, "", {std::move(lo), std::move(hi)}};
                out.initValue = "both";
                shown += ".." + hs;
            } else {
                out = {AstNode::Type::MatchRange, "", {std::move(lo)}};
                out.initValue = "lo";
                shown += "..";
            }
            return true;
        };
        AstNode lit;
        std::string shown;
        if (peek().type == TokenType::Identifier && peek().value == "_") {
            advance();
            arm.value = "_";
        } else if (peek().type == TokenType::Identifier && (peek().value == "Ok" || peek().value == "Err") &&
                   !(pos_ + 1 < tokens_.size() && tokens_[pos_ + 1].type == TokenType::Dot)) {
            arm.value = peek().value;
            advance();
            bindings(true);
        } else if (peek().type == TokenType::Identifier && (peek().value == "Some" || peek().value == "None") &&
                   !(pos_ + 1 < tokens_.size() && tokens_[pos_ + 1].type == TokenType::Dot)) {
            // Some, Some { v } and None: Option.Some and Option.None, the one value named as you like.
            arm.caseIsEnum = true;
            arm.armPositional = true;
            arm.value = "Option";
            arm.initValue = peek().value;
            advance();
            bindings(arm.initValue == "Some");
        } else if (peek().type == TokenType::Identifier) {
            // Enum.Variant or Enum.Variant { field1, field2 }. Parsed by hand: parseFactor()
            // would read { field } as a payload literal (fieldName: value).
            std::string enumName = peek().value;
            advance();
            if (!match(TokenType::Dot)) {
                throw std::runtime_error("a match arm is Enum.Variant, Ok, Err, a value (1, 'a', \"yes\", true) or _, "
                    "and '" + enumName + "' is none of them, at line " + std::to_string(line));
            }
            if (peek().type != TokenType::Identifier) {
                throw std::runtime_error("Expected variant name after '.' in match arm at line " + std::to_string(peek().line));
            }
            std::string variantName = peek().value;
            advance();
            arm.caseIsEnum = true;
            arm.value = enumName;
            arm.initValue = variantName;
            bindings();
        } else if (part(lit, shown)) {
            arm.armIsLiteral = true;
            arm.value = shown;
            arm.paramDefaults.push_back(std::move(lit));
            while (match(TokenType::BitOr)) {
                if (!part(lit, shown)) {
                    throw std::runtime_error("Expected a value after '|' in match arm at line " + std::to_string(peek().line));
                }
                arm.value += " | " + shown;
                arm.paramDefaults.push_back(std::move(lit));
            }
        } else {
            throw std::runtime_error("a match arm is Enum.Variant, Ok, Err, a value (1, 'a', \"yes\", true) or _, at line " +
                std::to_string(line));
        }
        if (match(TokenType::If)) {
            arm.armHasGuard = true;
            arm.paramDefaults.push_back(parseValueExpr());
        }
    }

    std::vector<AstNode> parseSwitchBody() {
        std::vector<AstNode> stmts;
        while (pos_ < tokens_.size()) {
            const Token& t = peek();
            if (t.type == TokenType::RBrace || t.type == TokenType::Case || t.type == TokenType::Default) break;
            if (t.type == TokenType::Semicolon) { advance(); continue; }  // an empty statement
            const size_t before = stmts.size();
            const size_t stmtLine = t.line;
            if (t.type == TokenType::Let) {
                stmts.push_back(parseVariable());
            } else if (t.type == TokenType::If) {
                stmts.push_back(parseIf());
            } else if (t.type == TokenType::Else) {
                AstNode* attachTo = nullptr;
                if (!stmts.empty() && stmts.back().type == AstNode::Type::IfElse) {
                    attachTo = &stmts.back();
                }
                if (!attachTo) {
                    throw std::runtime_error("else without matching if at line " + std::to_string(t.line));
                }
                advance();
                if (peek().type == TokenType::If) {
                    AstNode elseIfPart = parseIf();
                    attachTo->children.push_back(elseIfPart);
                } else {
                    if (!match(TokenType::LBrace)) {
                        throw std::runtime_error("Expected '{' after else at line " + std::to_string(peek().line));
                    }
                    AstNode elseBlock{AstNode::Type::Block, "", {}};
                    elseBlock.children = parseBlock();
                    attachTo->children.push_back(elseBlock);
                    if (!match(TokenType::RBrace)) {
                        throw std::runtime_error("Expected '}' at line " + std::to_string(peek().line));
                    }
                }
            } else if (t.type == TokenType::Switch) {
                stmts.push_back(parseSwitch());
            } else if (t.type == TokenType::Match) {
                stmts.push_back(parseMatch());
            } else if (t.type == TokenType::While) {
                stmts.push_back(parseWhile());
            } else if (t.type == TokenType::For) {
                stmts.push_back(parseFor());
            } else if (t.type == TokenType::Try) {
                stmts.push_back(parseTryCatch());
            } else if (t.type == TokenType::Throw) {
                stmts.push_back(parseThrowStmt());
            } else if (t.type == TokenType::InlineAsmBlock) {
                stmts.push_back(parseInlineAsm(false));
            } else if (t.type == TokenType::InlineCppBlock) {
                if (!modules_.inlineEnabled()) {
                    throw std::runtime_error("inline_cpp! requires #include <std/inline> at line " + std::to_string(t.line));
                }
                modules_.noteInlineCppBlock(peek().value);
                const Token& tok = peek();
                std::string body = tok.value;
                advance();
                AstNode node{AstNode::Type::InlineCpp, "", {}};
                node.value = std::move(body);
                stmts.push_back(std::move(node));
                if (peek().type == TokenType::Semicolon) advance();
            } else if (t.type == TokenType::Identifier && t.value == "io") {
                stmts.push_back(parseIoCall());
            } else if (t.type == TokenType::Identifier && t.value == "os" && osIsModule()) {
                stmts.push_back(parseOsCall());
            } else if (t.type == TokenType::Identifier && t.value == "dll") {
                stmts.push_back(parseDllCall());
            } else if (t.type == TokenType::Identifier && t.value == "file") {
                stmts.push_back(parseFileCall());
            } else if (t.type == TokenType::Identifier && t.value == "thread") {
                stmts.push_back(parseThreadCall());
            } else if (t.type == TokenType::Identifier && t.value == "time") {
                stmts.push_back(parseTimeCall());
            } else if (t.type == TokenType::Identifier && t.value == "random") {
                stmts.push_back(parseRandomCall());
            } else if (t.type == TokenType::Identifier && t.value == "term") {
                stmts.push_back(parseTermStmt());
            } else if (t.type == TokenType::Identifier && t.value == "gfx") {
                stmts.push_back(parseGfxCall(true));
            } else if (t.type == TokenType::Identifier && t.value == "gfx3d") {
                stmts.push_back(parseGfx3dCall(true));
            } else if (t.type == TokenType::Identifier && t.value == "ui" && pos_ + 1 < tokens_.size() &&
                       tokens_[pos_ + 1].type == TokenType::Dot) {
                stmts.push_back(parseUiCall(true));
            } else if (t.type == TokenType::Identifier && pos_ + 1 < tokens_.size() &&
                       (tokens_[pos_ + 1].type == TokenType::Dot || tokens_[pos_ + 1].type == TokenType::Arrow)) {
                const Token& id2 = tokens_[pos_ + 2];
                bool isPathFile = tokens_[pos_ + 1].type == TokenType::Dot &&
                    id2.type == TokenType::Identifier && (id2.value == "Write" || id2.value == "Append") &&
                    pos_ + 3 < tokens_.size() && tokens_[pos_ + 3].type == TokenType::LParen;
                if (isPathFile) {
                    stmts.push_back(parsePathVarFileCall());
                } else if (looksLikeDotMethodCallStmt()) {
                    stmts.push_back(parseExprStatement());
                } else {
                    stmts.push_back(parseMemberAssignment());
                }
            } else if (t.type == TokenType::Identifier && (t.value == "getprocessid" || t.value == "getpid") &&
                       pos_ + 1 < tokens_.size() && tokens_[pos_ + 1].type == TokenType::LParen) {
                stmts.push_back(parseOsGetProcessIdBareStmt());
            } else if (t.type == TokenType::Star) {
                stmts.push_back(parseDerefAssignment());
            } else if (t.type == TokenType::Delete) {
                stmts.push_back(parseDeleteStmt());
            } else if (t.type == TokenType::LParen || t.type == TokenType::Fn) {
                stmts.push_back(parseExprStatement());
            } else if (looksLikeStructLiteral()) {
                stmts.push_back(parseExprStatement());
            } else if (looksLikeQualifiedFnCall() ||
                       (t.type == TokenType::Identifier && pos_ + 1 < tokens_.size() &&
                        tokens_[pos_ + 1].type == TokenType::LParen)) {
                stmts.push_back(parseFnCall());
            } else if (t.type == TokenType::Goto) {
                stmts.push_back(parseGoto());
            } else if (t.type == TokenType::Identifier && pos_ + 1 < tokens_.size() &&
                       tokens_[pos_ + 1].type == TokenType::Colon) {
                stmts.push_back(parseLabel());
            } else if (t.type == TokenType::Identifier && pos_ + 1 < tokens_.size()) {
                TokenType next = tokens_[pos_ + 1].type;
                if (next == TokenType::LBracket) {
                    if (looksLikeIndexedDotCallStmt()) {
                        stmts.push_back(parseExprStatement());
                    } else {
                        stmts.push_back(parseIndexedAssignment());
                    }
                } else if (next == TokenType::Assign || next == TokenType::PlusAssign || next == TokenType::MinusAssign ||
                    next == TokenType::StarAssign || next == TokenType::SlashAssign || next == TokenType::PercentAssign ||
                    next == TokenType::BitAndAssign || next == TokenType::BitOrAssign || next == TokenType::BitXorAssign ||
                    next == TokenType::ShlAssign || next == TokenType::ShrAssign) {
                    stmts.push_back(parseAssignment());
                } else if (next == TokenType::PlusPlus || next == TokenType::MinusMinus) {
                    stmts.push_back(parseIncDec());
                } else {
                    throw std::runtime_error("Unexpected token at line " + std::to_string(t.line));
                }
            } else if (t.type == TokenType::Return) {
                stmts.push_back(parseReturn());
            } else if (t.type == TokenType::Break) {
                stmts.push_back(parseBreak());
            } else if (t.type == TokenType::Continue) {
                stmts.push_back(parseContinue());
            } else if (t.type == TokenType::Defer) {
                stmts.push_back(parseDefer());
            } else if (t.type != TokenType::Eof) {
                throw std::runtime_error(unexpectedToken(t));
            } else {
                break;
            }
            // Same as parseBlock: a statement in a case body has to carry its own origin, or a
            // later diagnostic about it falls back to the enclosing switch's line.
            for (size_t i = before; i < stmts.size(); ++i) stampSourceLoc(stmts[i], stmtLine);
        }
        return stmts;
    }

    AstNode parseWhile() {
        size_t line = peek().line;
        if (!match(TokenType::While)) {
            throw std::runtime_error("Expected 'while' at line " + std::to_string(line));
        }
        if (!match(TokenType::LParen)) {
            throw std::runtime_error("Expected '(' at line " + std::to_string(peek().line));
        }
        AstNode cond = parseTernary();
        if (!match(TokenType::RParen)) {
            throw std::runtime_error("Expected ')' at line " + std::to_string(peek().line));
        }
        AstNode block = parseBody();
        return {AstNode::Type::While, "", {cond, block}};
    }

    // inline_asm!(in a, out sum, inout n, clobber rcx rdx, att) { text }. The token carries
    // the operand list as written and the text, split by \x1f. At file scope there are no
    // operands: the text is assembly at the top of the file.
    AstNode parseInlineAsm(bool fileScope) {
        const Token tok = peek();
        if (!modules_.inlineEnabled()) {
            throw std::runtime_error("inline_asm! requires #include <std/inline> at line " + std::to_string(tok.line));
        }
        advance();
        const size_t cut = tok.value.find('\x1f');
        const std::string ops = tok.value.substr(0, cut);
        AstNode node{AstNode::Type::InlineAsm, "", {}};
        node.value = cut == std::string::npos ? std::string() : tok.value.substr(cut + 1);
        node.line = tok.line;
        node.declType = "intel";
        const std::string at = " at line " + std::to_string(tok.line);
        bool inClobber = false, dialectSaid = false;
        size_t i = 0;
        while (i < ops.size()) {
            size_t comma = ops.find(',', i);
            if (comma == std::string::npos) comma = ops.size();
            std::vector<std::string> words;
            std::string w;
            for (size_t k = i; k < comma; ++k) {
                const char c = ops[k];
                if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
                    if (!w.empty()) words.push_back(w), w.clear();
                } else {
                    w += c;
                }
            }
            if (!w.empty()) words.push_back(w);
            i = comma + 1;
            if (words.empty()) continue;
            const std::string& k = words[0];
            if (k == "in" || k == "out" || k == "inout") {
                if (words.size() != 2 || !isNexaIdent(words[1])) {
                    throw std::runtime_error("inline_asm! operand: write " + k + " name, one variable" + at);
                }
                for (const std::string& n : node.paramNames) {
                    if (n == words[1]) {
                        throw std::runtime_error("inline_asm! names '" + n + "' twice; for one that is read and "
                                                 "written, write inout " + n + at);
                    }
                }
                node.paramNames.push_back(words[1]);
                node.paramTypes.push_back(k);
                inClobber = false;
            } else if (k == "clobber" || inClobber) {
                for (size_t q = (k == "clobber" ? 1 : 0); q < words.size(); ++q) {
                    if (!node.initValue.empty()) node.initValue += ",";
                    node.initValue += words[q];
                }
                inClobber = true;
            } else if ((k == "intel" || k == "att") && words.size() == 1) {
                if (dialectSaid) throw std::runtime_error("inline_asm! says its syntax twice" + at);
                node.declType = k;
                dialectSaid = true;
            } else {
                throw std::runtime_error("inline_asm! does not know '" + k + "' (write in name, out name, inout "
                                         "name, clobber reg..., intel or att)" + at);
            }
        }
        if (fileScope && !node.paramNames.empty()) {
            throw std::runtime_error("a file-scope inline_asm! has no operands: it is assembly placed in the "
                                     "file, outside any function" + at);
        }
        if (peek().type == TokenType::Semicolon) advance();
        return node;
    }

    // A statement that starts with a token no statement starts with; a hint
    // where the token says what was meant.
    static std::string unexpectedToken(const Token& t) {
        if (t.type == TokenType::Const) {
            return "a constant is written with let: let const NAME = value; at line " + std::to_string(t.line);
        }
        return "Unexpected token at line " + std::to_string(t.line);
    }

    AstNode parseFor() {
        size_t line = peek().line;
        if (!match(TokenType::For)) {
            throw std::runtime_error("Expected 'for' at line " + std::to_string(line));
        }
        if (!match(TokenType::LParen)) {
            throw std::runtime_error("Expected '(' after for at line " + std::to_string(peek().line));
        }
        const Token& nameTok = peek();
        if (nameTok.type != TokenType::Identifier) {
            // for (;;) and for (let i = 0; ...) are C's; say what Nexa's are
            if (nameTok.type == TokenType::Semicolon || nameTok.type == TokenType::Let) {
                throw std::runtime_error("Nexa's loops are for (i, n) (i from 0 to n - 1), for (i in a..b) (a to b), "
                                         "for (x in xs) and while (cond); for (;;) is while (true) at line " +
                                         std::to_string(nameTok.line));
            }
            throw std::runtime_error("Expected loop variable name at line " + std::to_string(nameTok.line));
        }
        advance();
        std::string varName = nameTok.value;
        // for (x in coll) { ... }
        if (peek().type == TokenType::Identifier && peek().value == "in") {
            advance();
            AstNode collExpr = parseExpression();
            if (match(TokenType::DotDot)) {
                // for (i in a..b): a to b, both included; for (i in a..<b): a to b - 1.
                // A For whose children are the start, the body and the end, and the
                // step when `step s` follows (10..1 step -1 counts down).
                const bool open = match(TokenType::Less);
                AstNode endExpr = parseExpression();
                bool hasStep = false;
                AstNode stepExpr{AstNode::Type::ExprIntLiteral, "1", {}};
                if (peek().type == TokenType::Identifier && peek().value == "step") {
                    advance();
                    stepExpr = parseExpression();
                    hasStep = true;
                }
                if (!match(TokenType::RParen)) {
                    throw std::runtime_error(std::string("Expected ')' after for (... in a..b") +
                                             (hasStep ? " step s" : "") + ") at line " + std::to_string(peek().line));
                }
                AstNode block = parseBody();
                AstNode node{AstNode::Type::For, varName, {std::move(collExpr), std::move(block), std::move(endExpr)}};
                if (hasStep) node.children.push_back(std::move(stepExpr));
                node.initValue = open ? "..<" : "..";
                return node;
            }
            if (!match(TokenType::RParen)) {
                throw std::runtime_error("Expected ')' after for (... in ...) at line " + std::to_string(peek().line));
            }
            AstNode block = parseBody();
            return {AstNode::Type::ForIn, varName, {collExpr, block}};
        }
        // for (i, n) { ... }  or  for (k, v in m) { ... }
        if (!match(TokenType::Comma)) {
            throw std::runtime_error("Expected ',' or 'in' in for loop at line " + std::to_string(peek().line));
        }
        if (peek().type == TokenType::Identifier && pos_ + 1 < tokens_.size() &&
            tokens_[pos_ + 1].type == TokenType::Identifier && tokens_[pos_ + 1].value == "in") {
            std::string valueName = peek().value;
            advance();
            advance(); // 'in'
            AstNode collExpr = parseExpression();
            if (!match(TokenType::RParen)) {
                throw std::runtime_error("Expected ')' after for (... in ...) at line " + std::to_string(peek().line));
            }
            AstNode block = parseBody();
            AstNode node{AstNode::Type::ForIn, varName, {collExpr, block}};
            node.initValue = valueName;
            return node;
        }
        AstNode countExpr = parseExpression();
        if (!match(TokenType::RParen)) {
            throw std::runtime_error("Expected ')' after for loop count at line " + std::to_string(peek().line));
        }
        AstNode block = parseBody();
        AstNode forNode{AstNode::Type::For, varName, {countExpr, block}};
        return forNode;
    }

    AstNode parseIndexOrSliceOn(AstNode base) {
        size_t line = peek().line;
        if (peek().type == TokenType::Colon) {
            advance();
            AstNode node{AstNode::Type::ExprSlice, "", {}};
            node.children.push_back(std::move(base));
            if (peek().type == TokenType::RBracket) {
                node.initValue = "all";
            } else {
                node.initValue = "end";
                node.children.push_back(parseExpression());
            }
            if (!match(TokenType::RBracket)) {
                throw std::runtime_error("Expected ']' after slice at line " + std::to_string(peek().line));
            }
            return node;
        }
        // A full expression, so xs[flag ? 1 : 0] reads as an index: the ternary takes
        // its own ':' and only a ':' left over makes xs[a:b] a slice.
        AstNode start = parseValueExpr();
        if (match(TokenType::Colon)) {
            AstNode node{AstNode::Type::ExprSlice, "", {}};
            node.children.push_back(std::move(base));
            node.children.push_back(std::move(start));
            if (peek().type == TokenType::RBracket) {
                node.initValue = "start";
            } else {
                node.initValue = "both";
                node.children.push_back(parseExpression());
            }
            if (!match(TokenType::RBracket)) {
                throw std::runtime_error("Expected ']' after slice at line " + std::to_string(peek().line));
            }
            return node;
        }
        if (!match(TokenType::RBracket)) {
            throw std::runtime_error("Expected ']' at line " + std::to_string(line));
        }
        AstNode indexed{AstNode::Type::ExprArrayIndex, "", {}};
        indexed.children.push_back(std::move(base));
        indexed.children.push_back(std::move(start));
        return indexed;
    }

    // After an assignment target: "++"/"--" (already consumed) become += 1 /
    // -= 1 with no right-hand side to read; anything else reads the value.
    AstNode incDecOrValue(std::string& op) {
        if (op == "++" || op == "--") {
            op = op == "++" ? "+=" : "-=";
            return {AstNode::Type::ExprIntLiteral, "1", {}};
        }
        return parseValueExpr();
    }

    AstNode applyIndexAndDotPostfix(AstNode cur) {
        for (;;) {
            // Option[int].None: the '[' names a type, not an index.
            if (cur.type == AstNode::Type::ExprVarRef &&
                enumTypeParams_.count(typeAppBase(cur.value)) &&
                peek().type == TokenType::LBracket && looksLikeTypeAt(pos_ + 1)) {
                cur.value += parseTypeArgs();
                continue;
            }
            if (match(TokenType::LBracket)) {
                cur = parseIndexOrSliceOn(std::move(cur));
                // ops["dbl"](21), fs[0](4): a closure out of a map or slice, called.
                if (cur.type == AstNode::Type::ExprArrayIndex && peek().type == TokenType::LParen) {
                    return parsePostfixCalls(std::move(cur));
                }
                continue;
            }
            if (peek().type == TokenType::Dot || peek().type == TokenType::Arrow) {
                cur = parseDotChain(std::move(cur));
                continue;
            }
            break;
        }
        if (cur.type == AstNode::Type::ExprMember && !cur.isArrowMember &&
            peek().type == TokenType::LBrace && !cur.children.empty() &&
            cur.children[0].type == AstNode::Type::ExprVarRef) {
            const std::string base = typeAppBase(cur.children[0].value);
            if (enumFields_.count(base) && enumFields_[base].count(cur.value)) {
                cur = parseEnumPayloadLit(std::move(cur));
            }
        }
        return cur;
    }

    // Event.Click { x: 1, y: 2 }. The '{' is read only when Click holds fields,
    // so Color.Red stays the member it has always been.
    AstNode parseEnumPayloadLit(AstNode member) {
        const std::string en = member.children[0].value;
        const std::string variant = member.value;
        const auto& fields = enumFields_[typeAppBase(en)][variant];
        if (!match(TokenType::LBrace)) {
            throw std::runtime_error("Expected '{' after " + en + "." + variant + " at line " + std::to_string(peek().line));
        }
        AstNode lit{AstNode::Type::ExprEnumLit, en, {}};
        lit.initValue = variant;
        lit.line = member.line;
        lit.srcFile = member.srcFile;
        std::set<std::string> seen;
        while (peek().type != TokenType::RBrace) {
            if (peek().type == TokenType::Eof) {
                throw std::runtime_error("Unclosed " + en + "." + variant + " at line " + std::to_string(member.line));
            }
            const Token& ftok = peek();
            if (ftok.type != TokenType::Identifier) {
                throw std::runtime_error("Expected a field name in " + variant + " at line " + std::to_string(ftok.line));
            }
            bool known = false;
            for (const auto& f : fields) if (f.first == ftok.value) known = true;
            if (!known) {
                NexaSuggest near(ftok.value);
                for (const auto& f : fields) near.consider(f.first);
                throw std::runtime_error("Unknown field '" + ftok.value + "'" + near.text() + " in " + variant + " at line " +
                    std::to_string(ftok.line));
            }
            if (!seen.insert(ftok.value).second) {
                throw std::runtime_error("Duplicate field '" + ftok.value + "' in " + variant + " at line " +
                    std::to_string(ftok.line));
            }
            advance();
            if (!match(TokenType::Colon)) {
                throw std::runtime_error("Expected ':' after '" + ftok.value + "' at line " + std::to_string(peek().line));
            }
            lit.paramNames.push_back(ftok.value);
            lit.children.push_back(parseTernary());
            if (match(TokenType::Comma)) continue;
            break;
        }
        if (!match(TokenType::RBrace)) {
            throw std::runtime_error("Expected '}' after " + variant + " at line " + std::to_string(peek().line));
        }
        return lit;
    }

    // Parses a chain of `.field` / `->field` accesses and `.method(args)` calls on a base expression.
    AstNode parseDotChain(AstNode cur) {
        while (peek().type == TokenType::Dot || peek().type == TokenType::Arrow) {
            bool arrow = peek().type == TokenType::Arrow;
            advance();
            const Token& ftok = peek();
            if (ftok.type != TokenType::Identifier) {
                throw std::runtime_error(std::string("Expected field name after '") + (arrow ? "->" : ".") +
                    "' at line " + std::to_string(ftok.line));
            }
            advance();
            // value.method(args): core string methods — only with '.', not '->'
            if (!arrow && peek().type == TokenType::LParen) {
                std::string m = ftok.value;
                // The core string (and slice) methods, by name. How many arguments each
                // takes is checked in the transpiler's semantic pass, not here: only
                // there is it known whether the receiver is a string, a slice, or a
                // struct with a method of its own by this name -- which is then called.
                static const std::set<std::string> strMethods = {
                    "upper", "lower", "trim", "len", "contains", "starts_with", "ends_with",
                    "index_of", "last_index_of", "count", "repeat", "split", "tokens", "replace", "substring",
                    "__fmt"  // an f-string's {value:spec}; the lexer writes it, nobody else
                };
                if (strMethods.count(m)) {
                    advance();  // consume '('
                    AstNode call{AstNode::Type::StrMethod, m, {std::move(cur)}};
                    if (peek().type != TokenType::RParen) {
                        for (;;) {
                            call.children.push_back(parseValueExpr());
                            if (!match(TokenType::Comma) || peek().type == TokenType::RParen) break;  // a trailing comma is fine
                        }
                    }
                    if (!match(TokenType::RParen)) {
                        throw std::runtime_error("Expected ')' after ." + m + "(...) at line " + std::to_string(peek().line));
                    }
                    // xs.count(fn (x) { ... }): how many f says yes to -- a slice function,
                    // as xs.any(f) is; no string's count takes a function.
                    if (m == "count" && call.children.size() == 2 && call.children[1].type == AstNode::Type::ExprLambda) {
                        call.type = AstNode::Type::FnCall;
                        call.initValue = ".";
                    }
                    cur = std::move(call);
                    continue;
                }
            }
            if (peek().type == TokenType::LParen) {
                if (arrow) {
                    throw std::runtime_error("Methods use '.' not '->' at line " + std::to_string(ftok.line));
                }
                advance();
                AstNode call{AstNode::Type::FnCall, ftok.value, {}};
                call.initValue = ".";
                call.children.push_back(std::move(cur));
                if (peek().type != TokenType::RParen) {
                    for (;;) {
                        call.children.push_back(parseValueExpr());
                        if (!match(TokenType::Comma) || peek().type == TokenType::RParen) break;  // a trailing comma is fine
                    }
                }
                if (!match(TokenType::RParen)) {
                    throw std::runtime_error("Expected ')' after ." + ftok.value + "(...) at line " + std::to_string(peek().line));
                }
                cur = std::move(call);
                continue;
            }
            AstNode mem{AstNode::Type::ExprMember, ftok.value, {std::move(cur)}};
            mem.isArrowMember = arrow;
            cur = std::move(mem);
        }
        return cur;
    }

    // Arithmetic/bitwise level only. parseCondition() layers comparisons on top of this,
    // so this must NOT reach parseTernary() or the grammar becomes left-recursive.
    AstNode parseExpression() {
        return parseBitOr();
    }

    // Full expression: arithmetic, comparisons, && / || / !, and ?:. Use this wherever a
    // value is expected (call arguments, return values, array elements) so that
    // `f(a == b)`, `return a > b;` and `io.println(c ? 1 : 2)` parse as documented.
    AstNode parseValueExpr() {
        return parseTernary();
    }

    AstNode parseBitOr() {
        AstNode left = parseBitXor();
        while (match(TokenType::BitOr)) {
            AstNode n{AstNode::Type::ExprBitOr, "", {left, parseBitXor()}};
            left = n;
        }
        return left;
    }

    AstNode parseBitXor() {
        AstNode left = parseBitAnd();
        while (match(TokenType::BitXor)) {
            AstNode n{AstNode::Type::ExprBitXor, "", {left, parseBitAnd()}};
            left = n;
        }
        return left;
    }

    AstNode parseBitAnd() {
        AstNode left = parseShift();
        while (match(TokenType::BitAnd)) {
            AstNode n{AstNode::Type::ExprBitAnd, "", {left, parseShift()}};
            left = n;
        }
        return left;
    }

    AstNode parseShift() {
        AstNode left = parseAdditive();
        while (true) {
            if (match(TokenType::Shl)) {
                AstNode n{AstNode::Type::ExprShl, "", {left, parseAdditive()}};
                left = n;
            } else if (match(TokenType::Shr)) {
                AstNode n{AstNode::Type::ExprShr, "", {left, parseAdditive()}};
                left = n;
            } else {
                break;
            }
        }
        return left;
    }

    AstNode parseAdditive() {
        AstNode left = parseTerm();
        while (true) {
            if (match(TokenType::Plus)) {
                AstNode n{AstNode::Type::ExprAdd, "", {left, parseTerm()}};
                left = n;
            } else if (match(TokenType::Minus)) {
                AstNode n{AstNode::Type::ExprSub, "", {left, parseTerm()}};
                left = n;
            } else {
                break;
            }
        }
        return left;
    }

    AstNode parseTerm() {
        AstNode left = parseUnary();
        while (true) {
            if (match(TokenType::Star)) {
                AstNode n{AstNode::Type::ExprMul, "", {left, parseUnary()}};
                left = n;
            } else if (match(TokenType::Slash)) {
                AstNode n{AstNode::Type::ExprDiv, "", {left, parseUnary()}};
                left = n;
            } else if (match(TokenType::Percent)) {
                AstNode n{AstNode::Type::ExprMod, "", {left, parseUnary()}};
                left = n;
            } else {
                break;
            }
        }
        return left;
    }

    AstNode parseUnary() {
        NestGuard guard(*this, peek().line);
        // C-style cast: (int)x, (float)y, (string)z, ...
        if (peek().type == TokenType::LParen && pos_ + 2 < tokens_.size()) {
            const Token& t1 = tokens_[pos_ + 1];
            const Token& t2 = tokens_[pos_ + 2];
            if (t1.type == TokenType::Identifier && t2.type == TokenType::RParen) {
                const std::string& tn = t1.value;
                if (tn == "int" || tn == "short" || tn == "long" || tn == "size_t" ||
                    tn == "float" || tn == "float64" || tn == "float32" || tn == "char" ||
                    tn == "bool" || tn == "string") {
                    advance();  // (
                    advance();  // type
                    advance();  // )
                    AstNode inner = parseUnary();
                    // float64 is float: the cast keeps one spelling in the AST.
                    const std::string castTo = (tn == "float64") ? "float" : tn;
                    return {AstNode::Type::ExprCast, castTo, {std::move(inner)}};
                }
            }
            // (unsigned char|int|short|long)x
            if (t1.type == TokenType::Identifier && t1.value == "unsigned" &&
                pos_ + 3 < tokens_.size() &&
                tokens_[pos_ + 2].type == TokenType::Identifier &&
                (tokens_[pos_ + 2].value == "char" || tokens_[pos_ + 2].value == "int" ||
                 tokens_[pos_ + 2].value == "short" || tokens_[pos_ + 2].value == "long") &&
                tokens_[pos_ + 3].type == TokenType::RParen) {
                advance();  // (
                advance();  // unsigned
                std::string ut = "unsigned " + tokens_[pos_].value;
                advance();  // char|int|short|long
                advance();  // )
                AstNode inner = parseUnary();
                return {AstNode::Type::ExprCast, ut, {std::move(inner)}};
            }
        }
        if (match(TokenType::Minus)) {
            AstNode inner = parseUnary();
            AstNode zero{AstNode::Type::ExprIntLiteral, "0", {}};
            // Marked, so -x is emitted as a negation rather than 0 - x: the same for
            // integers, but for a float 0 - 0.0 is +0.0 where -0.0 is -0.0.
            zero.initValue = "unary-minus";
            return {AstNode::Type::ExprSub, "", {std::move(zero), std::move(inner)}};
        }
        if (match(TokenType::Not)) {
            AstNode inner = parseUnary();
            return {AstNode::Type::CondNot, "", {std::move(inner)}};
        }
        if (match(TokenType::BitNot)) {
            return {AstNode::Type::ExprBitNot, "", {parseUnary()}};
        }
        // *p  (dereference) — must be before parseFactor; distinct from binary *
        if (match(TokenType::Star)) {
            return {AstNode::Type::ExprDeref, "", {parseUnary()}};
        }
        // &x  (address-of) — distinct from binary &
        if (match(TokenType::BitAnd)) {
            return {AstNode::Type::ExprAddrOf, "", {parseUnary()}};
        }
        if (peek().type == TokenType::New) {
            return parseNewExpr();
        }
        if (peek().type == TokenType::Sizeof) {
            return parseSizeof();
        }
        return parseFactor();
    }

    // `{` where a value goes: a map literal when it is `{}` or a `:` comes before
    // any `;` at its own depth. A block never starts a value, so the test only
    // has to tell the two apart from what follows.
    bool looksLikeMapLiteral() const {
        if (peek().type != TokenType::LBrace || pos_ + 1 >= tokens_.size()) return false;
        if (tokens_[pos_ + 1].type == TokenType::RBrace) return true;
        int depth = 0;
        for (size_t i = pos_ + 1; i < tokens_.size(); i++) {
            const TokenType t = tokens_[i].type;
            if (t == TokenType::LParen || t == TokenType::LBracket || t == TokenType::LBrace) depth++;
            else if (t == TokenType::RParen || t == TokenType::RBracket || t == TokenType::RBrace) {
                if (depth == 0) return t == TokenType::RBrace;
                depth--;
            } else if (depth == 0) {
                if (t == TokenType::Colon) return true;
                if (t == TokenType::Semicolon || t == TokenType::Eof) return false;
            }
        }
        return false;
    }

    AstNode parseMapLiteral() {
        const size_t line = peek().line;
        if (!match(TokenType::LBrace)) {
            throw std::runtime_error("Expected '{' at line " + std::to_string(line));
        }
        AstNode node{AstNode::Type::ExprMapLiteral, "", {}};
        node.line = line;
        if (peek().type != TokenType::RBrace) {
            for (;;) {
                node.children.push_back(parseValueExpr());
                if (!match(TokenType::Colon)) {
                    throw std::runtime_error("Expected ':' between a key and its value in a map literal at line " +
                                             std::to_string(peek().line));
                }
                node.children.push_back(parseValueExpr());
                if (!match(TokenType::Comma)) break;
                if (peek().type == TokenType::RBrace) break;  // trailing comma
            }
        }
        if (!match(TokenType::RBrace)) {
            throw std::runtime_error("Expected '}' or ',' in a map literal at line " + std::to_string(peek().line));
        }
        return node;
    }

    AstNode parseArrayLiteral() {
        if (!match(TokenType::LBracket)) {
            throw std::runtime_error("Expected '[' at line " + std::to_string(peek().line));
        }
        AstNode node{AstNode::Type::ExprArrayLiteral, "", {}};
        if (peek().type != TokenType::RBracket) {
            for (;;) {
                node.children.push_back(parseValueExpr());
                if (!match(TokenType::Comma)) break;
                // a comma after the last element, as a list one per line has
                if (peek().type == TokenType::RBracket) break;
            }
        }
        if (!match(TokenType::RBracket)) {
            throw std::runtime_error("Expected ']' at line " + std::to_string(peek().line));
        }
        return node;
    }

    // Every primary expression flows through here, so this is the one place that has to
    // stamp expression nodes for later semantic diagnostics (undefined names, bad fields).
    AstNode parseFactor() {
        const size_t exprLine = peek().line;
        AstNode n = parseFactorInner();
        stampSourceLoc(n, exprLine);
        // expr? -- pass an error up. A '?' is this rather than a ternary's when
        // what follows it cannot start an expression: `f()?;`, `f()?)`, `f()?.x`,
        // `f()? == 3`. A ternary's '?' is always followed by its then-value.
        while (peek().type == TokenType::Question && pos_ + 1 < tokens_.size() &&
               questionIsTry()) {
            const size_t qline = peek().line;
            advance();
            AstNode t{AstNode::Type::ExprTry, "", {std::move(n)}};
            t.line = qline;
            n = applyIndexAndDotPostfix(std::move(t));
        }
        return n;
    }

    static bool endsTryOperand(TokenType t) {
        switch (t) {
            case TokenType::Semicolon: case TokenType::RParen: case TokenType::RBracket:
            case TokenType::RBrace: case TokenType::Comma: case TokenType::Colon:
            case TokenType::Dot: case TokenType::Arrow: case TokenType::Question:
            case TokenType::Equals: case TokenType::NotEquals: case TokenType::And: case TokenType::Or:
            case TokenType::Less: case TokenType::LessEq: case TokenType::Greater: case TokenType::GreaterEq:
            case TokenType::Plus: case TokenType::Slash: case TokenType::Percent:
            case TokenType::Shl: case TokenType::Shr: case TokenType::BitOr: case TokenType::BitXor:
            case TokenType::Assign: case TokenType::Eof:
                return true;
            default:
                return false;
        }
    }

    // The '?' at pos_: `expr?` rather than a ternary's. Past the tokens that
    // cannot start an expression, four can be either -- `x? * 2` or `c ? *p : q`,
    // `x? - 1` or `c ? -1 : 2` -- and a ternary is told by its ':' coming at
    // the same depth before the expression ends.
    bool questionIsTry() const {
        if (pos_ + 1 >= tokens_.size()) return true;
        const TokenType next = tokens_[pos_ + 1].type;
        if (endsTryOperand(next)) return true;
        if (next != TokenType::Star && next != TokenType::Minus && next != TokenType::BitAnd && next != TokenType::Not) {
            return false;
        }
        int depth = 0;
        for (size_t i = pos_ + 1; i < tokens_.size(); i++) {
            const TokenType t = tokens_[i].type;
            if (t == TokenType::LParen || t == TokenType::LBracket || t == TokenType::LBrace) depth++;
            else if (t == TokenType::RParen || t == TokenType::RBracket || t == TokenType::RBrace) {
                if (depth == 0) return true;
                depth--;
            } else if (depth == 0) {
                if (t == TokenType::Colon) return false;
                if (t == TokenType::Semicolon || t == TokenType::Comma || t == TokenType::Eof) return true;
            }
        }
        return true;
    }

    AstNode parseFactorInner() {
        if (peek().type == TokenType::Match) {
            return parseMatchValue();
        }
        if (peek().type == TokenType::Fn) {
            return parsePostfixCalls(parseLambda());
        }
        if (looksLikeStructLiteral()) {
            return parsePostfixCalls(parseStructLiteral());
        }
        if (peek().type == TokenType::LBracket) {
            return applyIndexAndDotPostfix(parseArrayLiteral());
        }
        if (looksLikeMapLiteral()) {
            return applyIndexAndDotPostfix(parseMapLiteral());
        }
        if (match(TokenType::Number)) {
            return {AstNode::Type::ExprIntLiteral, tokens_[pos_ - 1].value, {}};
        }
        if (match(TokenType::Float)) {
            return {AstNode::Type::ExprFloatLiteral, tokens_[pos_ - 1].value, {}};
        }
        if (match(TokenType::Char)) {
            return {AstNode::Type::ExprCharLiteral, tokens_[pos_ - 1].value, {}};
        }
        if (match(TokenType::True)) {
            return {AstNode::Type::ExprBoolLiteral, "true", {}};
        }
        if (match(TokenType::False)) {
            return {AstNode::Type::ExprBoolLiteral, "false", {}};
        }
        if (peek().type == TokenType::Identifier && peek().value == "null") {
            advance();
            return {AstNode::Type::ExprNull, "null", {}};
        }
        if (match(TokenType::String)) {
            return applyIndexAndDotPostfix({AstNode::Type::ExprStringLiteral, tokens_[pos_ - 1].value, {}});
        }
        if (peek().type == TokenType::Identifier && peek().value == "io" && pos_ + 2 < tokens_.size() &&
            tokens_[pos_ + 1].type == TokenType::Dot && tokens_[pos_ + 2].type == TokenType::Identifier) {
            std::string method = tokens_[pos_ + 2].value;
            // A builtin's result takes methods and indexing like any value:
            // io.readln().trim(), os.getenv("HOME").upper(), file.read(p).split(",")[0].
            if (method == "readln") return applyIndexAndDotPostfix(parseIoReadlnExpr());
            if (method == "read_int") return applyIndexAndDotPostfix(parseIoReadIntExpr());
            if (method == "eof") return parseIoEofExpr();
            if (method == "getline") return applyIndexAndDotPostfix(parseIoGetlineExpr());
            if (method == "to_int" || method == "to_float" || method == "parse_int" ||
                method == "parse_long" || method == "parse_float") return applyIndexAndDotPostfix(parseIoToIntExpr());
            if (method == "trim") return applyIndexAndDotPostfix(parseIoTrimExpr());
            // Any other io.<method>(...) call would fall through to the plain
            // identifier path and die as "Undefined variable 'io'", which
            // blames the wrong word. Bare io.<field> (no call) still falls
            // through, in case `io` is someone's struct variable.
            if (pos_ + 3 < tokens_.size() && tokens_[pos_ + 3].type == TokenType::LParen) {
                std::string what;
                if (method == "print") what = "io.print(text) writes the text";
                else if (method == "println") what = "io.println(text) writes the text and ends the line";
                else if (method == "eprint") what = "io.eprint(text) writes the text to stderr";
                else if (method == "eprintln") what = "io.eprintln(text) writes the text to stderr and ends the line";
                else if (method == "flush") what = "io.flush() pushes the buffered output out";
                if (!what.empty()) {
                    throw std::runtime_error(what + "; you aren't allowed to turn it into a variable at line " +
                                             std::to_string(peek().line));
                }
                throw std::runtime_error("Unknown io method 'io." + method + "'" + ioSuggest(method) + " at line " +
                                         std::to_string(peek().line));
            }
        }
        if (peek().type == TokenType::Identifier && peek().value == "os" && osIsModule() && pos_ + 2 < tokens_.size() &&
            tokens_[pos_ + 1].type == TokenType::Dot && tokens_[pos_ + 2].type == TokenType::Identifier) {
            std::string method = tokens_[pos_ + 2].value;
            if (method == "getenv") return applyIndexAndDotPostfix(parseOsGetenv());
            if (method == "system") return applyIndexAndDotPostfix(parseOsExec());
            if (method == "platform") return applyIndexAndDotPostfix(parseOsPlatform());
            if (method == "exe_dir") return applyIndexAndDotPostfix(parseOsExeDir());
            if (method == "hostname") return applyIndexAndDotPostfix(parseOsHostname());
            if (method == "local_ip") return applyIndexAndDotPostfix(parseOsLocalIp());
            if (method == "username" || method == "user") return applyIndexAndDotPostfix(parseOsUsername());
            if (method == "home") return applyIndexAndDotPostfix(parseOsHome());
            if (method == "getprocessid" || method == "getpid" || method == "GetProcessID") return applyIndexAndDotPostfix(parseOsGetProcessId());
            if (method == "grepkeys" || method == "getkey") return applyIndexAndDotPostfix(parseOsGrepKeys());
            if (method == "keypressed") return applyIndexAndDotPostfix(parseOsKeyPressed());
            if (method == "get_volume") return applyIndexAndDotPostfix(parseOsGetVolume());
            if (method == "get_brightness") return applyIndexAndDotPostfix(parseOsGetBrightness());
            if (method == "clip_get") return applyIndexAndDotPostfix(parseOsClipGet());
            // Any other os.* expression (load, play, spawn, cwd, ...) goes through parseOsCall.
            // Do not fall through to identifier + parseDotChain — that treats os.load as a string method.
            return applyIndexAndDotPostfix(parseOsCall(false, true));
        }
        if (peek().type == TokenType::Identifier && (peek().value == "getprocessid" || peek().value == "getpid") &&
            pos_ + 1 < tokens_.size() && tokens_[pos_ + 1].type == TokenType::LParen) {
            return applyIndexAndDotPostfix(parseOsGetProcessIdBareExpr());
        }
        if (peek().type == TokenType::Identifier && peek().value == "file" && pos_ + 2 < tokens_.size() &&
            tokens_[pos_ + 1].type == TokenType::Dot && tokens_[pos_ + 2].type == TokenType::Identifier) {
            return applyIndexAndDotPostfix(parseFileExpr());
        }
        // dll.load(path) as a value: h = dll.load(...), f(dll.load(...)). A let's
        // initializer is read where the let is, so this is everything else.
        if (peek().type == TokenType::Identifier && peek().value == "dll" && pos_ + 2 < tokens_.size() &&
            tokens_[pos_ + 1].type == TokenType::Dot && tokens_[pos_ + 2].type == TokenType::Identifier &&
            tokens_[pos_ + 2].value == "load") {
            const size_t line = peek().line;
            if (!modules_.hasDll()) {
                throw std::runtime_error("dll.load requires #include <std/dll> at line " + std::to_string(line));
            }
            pos_ += 3;
            if (!match(TokenType::LParen)) {
                throw std::runtime_error("Expected '(' after dll.load at line " + std::to_string(peek().line));
            }
            AstNode node{AstNode::Type::DllLoad, "", {}};
            node.line = line;
            node.children.push_back(parseTernary());
            if (!match(TokenType::RParen)) {
                throw std::runtime_error("Expected ')' after dll.load(path at line " + std::to_string(peek().line));
            }
            return node;
        }
        if (peek().type == TokenType::Identifier && peek().value == "random" && pos_ + 2 < tokens_.size() &&
            tokens_[pos_ + 1].type == TokenType::Dot && tokens_[pos_ + 2].type == TokenType::Identifier &&
            tokens_[pos_ + 2].value == "int") {
            return applyIndexAndDotPostfix(parseRandomInt());
        }
        if (peek().type == TokenType::Identifier && peek().value == "random" && pos_ + 2 < tokens_.size() &&
            tokens_[pos_ + 1].type == TokenType::Dot && tokens_[pos_ + 2].type == TokenType::Identifier &&
            isRandomValueMethod(tokens_[pos_ + 2].value)) {
            return applyIndexAndDotPostfix(parseRandomExpr());
        }
        if (peek().type == TokenType::Identifier && peek().value == "math" && pos_ + 2 < tokens_.size() &&
            tokens_[pos_ + 1].type == TokenType::Dot && tokens_[pos_ + 2].type == TokenType::Identifier) {
            return applyIndexAndDotPostfix(parseMathCall());
        }
        if (peek().type == TokenType::Identifier && peek().value == "physics" && pos_ + 2 < tokens_.size() &&
            tokens_[pos_ + 1].type == TokenType::Dot && tokens_[pos_ + 2].type == TokenType::Identifier) {
            return applyIndexAndDotPostfix(parsePhysicsCall());
        }
        if (peek().type == TokenType::Identifier && peek().value == "term" && pos_ + 2 < tokens_.size() &&
            tokens_[pos_ + 1].type == TokenType::Dot && tokens_[pos_ + 2].type == TokenType::Identifier) {
            return applyIndexAndDotPostfix(parseTermCall());
        }
        if (peek().type == TokenType::Identifier && peek().value == "crypto" && pos_ + 2 < tokens_.size() &&
            tokens_[pos_ + 1].type == TokenType::Dot && tokens_[pos_ + 2].type == TokenType::Identifier) {
            return applyIndexAndDotPostfix(parseCryptoCall());
        }
        if (peek().type == TokenType::Identifier && peek().value == "gfx" && pos_ + 2 < tokens_.size() &&
            tokens_[pos_ + 1].type == TokenType::Dot && tokens_[pos_ + 2].type == TokenType::Identifier) {
            return applyIndexAndDotPostfix(parseGfxCall(false, true));
        }
        if (peek().type == TokenType::Identifier && peek().value == "gfx3d" && pos_ + 2 < tokens_.size() &&
            tokens_[pos_ + 1].type == TokenType::Dot && tokens_[pos_ + 2].type == TokenType::Identifier) {
            return applyIndexAndDotPostfix(parseGfx3dCall(false, true));
        }
        if (peek().type == TokenType::Identifier && peek().value == "http" && pos_ + 2 < tokens_.size() &&
            tokens_[pos_ + 1].type == TokenType::Dot &&
            (tokens_[pos_ + 2].type == TokenType::Identifier || tokens_[pos_ + 2].type == TokenType::Delete)) {
            return applyIndexAndDotPostfix(parseHttpCall());
        }
        if (peek().type == TokenType::Identifier && peek().value == "tcp" && pos_ + 2 < tokens_.size() &&
            tokens_[pos_ + 1].type == TokenType::Dot && tokens_[pos_ + 2].type == TokenType::Identifier) {
            return applyIndexAndDotPostfix(parseTcpCall());
        }
        if (peek().type == TokenType::Identifier && peek().value == "upnp" && pos_ + 2 < tokens_.size() &&
            tokens_[pos_ + 1].type == TokenType::Dot && tokens_[pos_ + 2].type == TokenType::Identifier) {
            return applyIndexAndDotPostfix(parseUpnpCall());
        }
        if (peek().type == TokenType::Identifier && peek().value == "udp" && pos_ + 2 < tokens_.size() &&
            tokens_[pos_ + 1].type == TokenType::Dot && tokens_[pos_ + 2].type == TokenType::Identifier) {
            return applyIndexAndDotPostfix(parseUdpCall());
        }
        if (peek().type == TokenType::Identifier && peek().value == "json" && pos_ + 2 < tokens_.size() &&
            tokens_[pos_ + 1].type == TokenType::Dot && tokens_[pos_ + 2].type == TokenType::Identifier) {
            return applyIndexAndDotPostfix(parseJsonCall());
        }
        if (peek().type == TokenType::Identifier && peek().value == "time" && pos_ + 2 < tokens_.size() &&
            tokens_[pos_ + 1].type == TokenType::Dot && tokens_[pos_ + 2].type == TokenType::Identifier) {
            std::string method = tokens_[pos_ + 2].value;
            if (method == "seconds") return applyIndexAndDotPostfix(parseTimeSeconds());
            if (method == "milliseconds") return applyIndexAndDotPostfix(parseTimeMilliseconds());
            if (method == "now_ms") return applyIndexAndDotPostfix(parseTimeNowMs());
            if (timeWallArity(method) >= 0) return applyIndexAndDotPostfix(parseTimeWall(method));
        }
        if (peek().type == TokenType::Identifier && peek().value == "thread" && pos_ + 2 < tokens_.size() &&
            tokens_[pos_ + 1].type == TokenType::Dot && tokens_[pos_ + 2].type == TokenType::Identifier) {
            std::string method = tokens_[pos_ + 2].value;
            if (method == "worker") return applyIndexAndDotPostfix(parseThreadWorkerExpr());
            if (method == "mutex") {
                const size_t line = peek().line;
                if (!modules_.hasThread()) {
                    throw std::runtime_error("thread.mutex requires #include <std/thread> at line " + std::to_string(line));
                }
                advance(); advance(); advance();  // thread . mutex
                if (!match(TokenType::LParen) || !match(TokenType::RParen)) {
                    throw std::runtime_error("thread.mutex() takes nothing at line " + std::to_string(line));
                }
                AstNode m{AstNode::Type::ThreadMutex, "", {}};
                m.line = line;
                return m;
            }
            if ((method == "lock" || method == "unlock") && pos_ + 3 < tokens_.size() &&
                tokens_[pos_ + 3].type == TokenType::LParen) {
                throw std::runtime_error("thread." + method + "(m) " + (method == "lock" ? "waits for the mutex and takes it" : "lets the mutex go") +
                                         "; it hands nothing back, so it stands on its own: thread." + method +
                                         "(m); at line " + std::to_string(peek().line));
            }
            if (method == "spawn") return applyIndexAndDotPostfix(parseThreadSpawnExpr());
        }
        if (peek().type == TokenType::Identifier && peek().value == "ui" && pos_ + 2 < tokens_.size() &&
            tokens_[pos_ + 1].type == TokenType::Dot && tokens_[pos_ + 2].type == TokenType::Identifier) {
            return applyIndexAndDotPostfix(parseUiCall(false, true));
        }
        if (peek().type == TokenType::Identifier &&
            (peek().value == "ok" || peek().value == "err") &&
            pos_ + 1 < tokens_.size() && tokens_[pos_ + 1].type == TokenType::LParen) {
            return applyIndexAndDotPostfix(parseResultMake());
        }
        if (someBuiltin_ && peek().type == TokenType::Identifier && peek().value == "Some" &&
            pos_ + 1 < tokens_.size() && tokens_[pos_ + 1].type == TokenType::LParen) {
            // Some(x) is Option.Some { value: x }.
            const size_t line = peek().line;
            advance();
            advance();
            if (peek().type == TokenType::RParen) {
                throw std::runtime_error("Some(...) holds one value: Some(x), at line " + std::to_string(line));
            }
            AstNode lit{AstNode::Type::ExprEnumLit, "Option", {}};
            lit.initValue = "Some";
            lit.line = line;
            lit.srcFile = currentFilePath_;
            lit.paramNames.push_back("value");
            lit.children.push_back(parseValueExpr());
            if (!match(TokenType::RParen)) {
                throw std::runtime_error("Some(...) holds one value: Some(x), at line " + std::to_string(peek().line));
            }
            return lit;
        }
        if (noneBuiltin_ && peek().type == TokenType::Identifier && peek().value == "None" &&
            !(pos_ + 1 < tokens_.size() && (tokens_[pos_ + 1].type == TokenType::Dot ||
                                            tokens_[pos_ + 1].type == TokenType::LParen))) {
            // A bare None is Option.None, typed by what it stands beside.
            AstNode base{AstNode::Type::ExprVarRef, "Option", {}};
            base.line = peek().line;
            base.srcFile = currentFilePath_;
            AstNode mem{AstNode::Type::ExprMember, "None", {std::move(base)}};
            mem.line = peek().line;
            mem.srcFile = currentFilePath_;
            advance();
            return mem;
        }
        if (peek().type == TokenType::Identifier && peek().value == "len" && pos_ + 1 < tokens_.size() &&
            tokens_[pos_ + 1].type == TokenType::LParen) {
            return applyIndexAndDotPostfix(parseLenExpr());
        }
        if (peek().type == TokenType::Identifier && peek().value == "trim" && pos_ + 1 < tokens_.size() &&
            tokens_[pos_ + 1].type == TokenType::LParen) {
            return applyIndexAndDotPostfix(parseTrimExpr());
        }
        // bits(x): a float's raw bits as an unsigned int (float32) or unsigned long
        // (float); from_bits32(u) / from_bits64(u) turn them back.
        if (peek().type == TokenType::Identifier &&
            (peek().value == "bits" || peek().value == "from_bits32" || peek().value == "from_bits64") &&
            pos_ + 1 < tokens_.size() && tokens_[pos_ + 1].type == TokenType::LParen) {
            const std::string name = peek().value;
            const size_t line = peek().line;
            advance();
            advance();
            if (peek().type == TokenType::RParen) {
                throw std::runtime_error(name + "(" + (name == "bits" ? "x" : "u") + ") takes one value at line " +
                                         std::to_string(line));
            }
            AstNode arg = parseValueExpr();
            if (!match(TokenType::RParen)) {
                throw std::runtime_error(name + "(...) takes one value at line " + std::to_string(line));
            }
            AstNode n{AstNode::Type::ExprBits, name, {std::move(arg)}};
            n.line = line;
            return applyIndexAndDotPostfix(std::move(n));
        }
        if (peek().type == TokenType::Identifier && isFilePrefix(peek().value) &&
            pos_ + 2 < tokens_.size() && tokens_[pos_ + 1].type == TokenType::Dot &&
            tokens_[pos_ + 2].type == TokenType::Identifier) {
            const std::string q = peek().value + "." + tokens_[pos_ + 2].value;
            const bool call = pos_ + 3 < tokens_.size() && tokens_[pos_ + 3].type == TokenType::LParen;
            if (call) return applyIndexAndDotPostfix(parseFnCallExpr());
            advance();
            advance();
            advance();
            return applyIndexAndDotPostfix({AstNode::Type::ExprVarRef, q, {}});
        }
        if (looksLikeQualifiedFnCall() ||
            (peek().type == TokenType::Identifier && pos_ + 1 < tokens_.size() &&
             tokens_[pos_ + 1].type == TokenType::LParen)) {
            return applyIndexAndDotPostfix(parseFnCallExpr());
        }
        // cfg::limit, ns::Color::Green: a C++ header's value, named the C++ way.
        if ((peek().type == TokenType::Identifier && pos_ + 1 < tokens_.size() &&
             tokens_[pos_ + 1].type == TokenType::ColonColon) ||
            (peek().type == TokenType::ColonColon && pos_ + 1 < tokens_.size() &&
             tokens_[pos_ + 1].type == TokenType::Identifier)) {
            return applyIndexAndDotPostfix({AstNode::Type::ExprVarRef, parseCppQualifiedName(), {}});
        }
        if (match(TokenType::Identifier)) {
            std::string name = tokens_[pos_ - 1].value;
            return applyIndexAndDotPostfix({AstNode::Type::ExprVarRef, name, {}});
        }
        if (match(TokenType::LParen)) {
            // Use the full top-level (parseTernary) so parenthesized boolean expressions
            // such as (a && b) and (flag ? "a" : "b") parse in arithmetic contexts.
            AstNode e = parseTernary();
            if (peek().type == TokenType::Comma) {
                // (a, b): a tuple, the struct literal __tup2 { _0: a, _1: b }.
                AstNode tup{AstNode::Type::ExprStructLit, "", {}};
                tup.children.push_back(std::move(e));
                while (match(TokenType::Comma) && peek().type != TokenType::RParen) {
                    tup.children.push_back(parseTernary());
                }
                if (!match(TokenType::RParen)) {
                    throw std::runtime_error("Expected ')' after the tuple at line " + std::to_string(peek().line));
                }
                tup.value = tupleStructName(tup.children.size());
                for (size_t i = 0; i < tup.children.size(); i++) tup.paramNames.push_back("_" + std::to_string(i));
                return parsePostfixCalls(std::move(tup));
            }
            if (!match(TokenType::RParen)) {
                throw std::runtime_error("Expected ')' at line " + std::to_string(peek().line));
            }
            return parsePostfixCalls(std::move(e));
        }
        throw std::runtime_error("Expected number, variable, or (expression) at line " + std::to_string(peek().line));
    }

    AstNode parseIoCall() {
        size_t line = peek().line;
        if (!modules_.hasIo()) {
            throw std::runtime_error("io.* requires #include <std/io> at line " + std::to_string(line));
        }
        if (!match(TokenType::Identifier) || tokens_[pos_ - 1].value != "io") {
            throw std::runtime_error("Expected 'io' at line " + std::to_string(line));
        }
        if (!match(TokenType::Dot)) {
            throw std::runtime_error("Expected '.' at line " + std::to_string(peek().line));
        }
        const Token& methodTok = peek();
        if (methodTok.type != TokenType::Identifier) {
            throw std::runtime_error("Expected io method (print, println, flush, ...) at line " +
                                     std::to_string(methodTok.line));
        }
        std::string method = methodTok.value;
        advance();
        if (method == "flush") {
            if (!match(TokenType::LParen)) {
                throw std::runtime_error("Expected '(' after io.flush at line " + std::to_string(peek().line));
            }
            if (!match(TokenType::RParen)) {
                throw std::runtime_error("Expected ')' after io.flush() at line " + std::to_string(peek().line));
            }
            if (!match(TokenType::Semicolon)) {
                throw std::runtime_error("Expected ';' at line " + std::to_string(peek().line));
            }
            return {AstNode::Type::IoFlush, "", {}};
        }
        // io.eprint / io.eprintln are print / println to stderr: the same
        // node, marked, so they format exactly the same way.
        const bool toStderr = (method == "eprint" || method == "eprintln");
        if (toStderr) method = method.substr(1);
        bool isPrintln = (method == "println");
        if (method != "print" && !isPrintln) {
            std::string hint = ioValueCallHint(method);
            if (!hint.empty()) {
                throw std::runtime_error(hint + "; you aren't allowed to call it as a statement at line " +
                                         std::to_string(methodTok.line));
            }
            throw std::runtime_error("Unknown io method 'io." + method + "'" + ioSuggest(method) + " at line " +
                                     std::to_string(methodTok.line));
        }
        if (!match(TokenType::LParen)) {
            throw std::runtime_error("Expected '(' at line " + std::to_string(peek().line));
        }
        const Token& argTok = peek();
        AstNode result{isPrintln ? AstNode::Type::IoPrintln : AstNode::Type::IoPrint, "", {}};
        if (toStderr) result.initValue = "stderr";
        if (argTok.type == TokenType::String || argTok.type == TokenType::Number ||
            argTok.type == TokenType::Identifier || argTok.type == TokenType::LParen ||
            argTok.type == TokenType::True || argTok.type == TokenType::False ||
            argTok.type == TokenType::Float || argTok.type == TokenType::Char ||
            argTok.type == TokenType::Star || argTok.type == TokenType::BitAnd ||
            argTok.type == TokenType::Minus || argTok.type == TokenType::Not ||
            argTok.type == TokenType::BitNot || argTok.type == TokenType::New ||
            argTok.type == TokenType::Sizeof || argTok.type == TokenType::LBracket ||
            argTok.type == TokenType::Match) {
            result.children.push_back(parseValueExpr());
            while (match(TokenType::Comma)) {
                result.children.push_back(parseValueExpr());
            }
        } else {
            throw std::runtime_error("Expected string or expression at line " + std::to_string(argTok.line));
        }
        if (!match(TokenType::RParen)) {
            throw std::runtime_error("Expected ')' at line " + std::to_string(peek().line));
        }
        if (!match(TokenType::Semicolon)) {
            throw std::runtime_error("Expected ';' at line " + std::to_string(peek().line));
        }
        return result;
    }

    void finishOsCall(bool requireSemicolon, size_t line) {
        if (requireSemicolon && !match(TokenType::Semicolon)) {
            throw std::runtime_error("Expected ';' at line " + std::to_string(line));
        }
    }

    // The other side of the void/value split for io.*: these hand a value
    // back, so a bare `io.readln();` statement would read a line only to drop
    // it. parseIoCall names the call instead of failing with the print/println
    // parse error, and parsePrimary's io branch uses the same names when a
    // statement-only io call is written in value position.
    // " (did you mean 'io.println'?)" for a misspelled io./os. name, or "".
    // Only built while an error message is.
    static std::string ioSuggest(const std::string& m) {
        NexaSuggest near(m, "io.");
        near.considerList("print, println, eprint, eprintln, flush, readln, read_line, read_int, eof, getline, "
                          "to_int, to_float, parse_int, parse_long, parse_float, trim");
        return near.text();
    }
    static std::string osSuggest(const std::string& m) {
        NexaSuggest near(m, "os.");
        near.considerList(
            "alloc_console, arch, avail_mem, cache_dir, chdir, clip_get, clip_set, config_dir, cpu_count, cwd, "
            "desktop, endian, env, environ, exe_dir, executable, exit, get_brightness, get_volume, getenv, getkey, "
            "getpid, getprocessid, hideconsolewindow, home, hostname, inject, inject_dll, isatty, keypressed, kill, "
            "lang, lock, logout, maximizeconsolewindow, messagebox, minimizeconsolewindow, mute, newline, notify, "
            "page_size, path_sep, peak_mem, platform, reboot, set_brightness, set_volume, setenv, shell, showconsolewindow, "
            "shutdown, spawn, spawn_at, spawn_wait, suspend, system, tempdir, toggle_mute, total_mem, type_text, "
            "unmute, unsetenv, uptime, used_mem, user, username, wait, which");
        return near.text();
    }

    static std::string ioValueCallHint(const std::string& m) {
        if (m == "readln") return "io.readln() reads a line and hands it back";
        if (m == "read_int") return "io.read_int() reads a line as an int and hands it back";
        if (m == "getline") return "io.getline(text, at) picks a line out of the text";
        if (m == "to_int") return "io.to_int(s) turns the text into an int";
        if (m == "to_float") return "io.to_float(s) turns the text into a float";
        if (m == "parse_int") return "io.parse_int(s) turns the text into a Result[int]";
        if (m == "parse_long") return "io.parse_long(s) turns the text into a Result[long]";
        if (m == "parse_float") return "io.parse_float(s) turns the text into a Result[float]";
        if (m == "trim") return "io.trim(s) trims the whitespace off";
        return std::string();
    }

    // The same void/value split gfxVoidCallHint draws, for os.*. These are the
    // `static void __nexa_os_*` builtins: the transpiler only emits them from
    // the statement walk, so in value position the call is dropped on the
    // floor and the variable silently becomes 0 — `let x = os.exit(1);` would
    // not exit. Refusing them in the parser is the whole fix.
    static std::string osVoidCallHint(const std::string& m) {
        if (m == "lock") return "os.lock() locks the screen";
        if (m == "shutdown") return "os.shutdown() powers the machine off";
        if (m == "reboot") return "os.reboot() restarts the machine";
        if (m == "suspend") return "os.suspend() sleeps the machine";
        if (m == "logout") return "os.logout() ends the session";
        if (m == "mute") return "os.mute() silences the output";
        if (m == "unmute") return "os.unmute() restores the output";
        if (m == "toggle_mute") return "os.toggle_mute() flips the mute";
        if (m == "set_volume") return "os.set_volume(v) sets the output level";
        if (m == "set_brightness") return "os.set_brightness(v) sets the screen level";
        if (m == "clip_set") return "os.clip_set(s) writes the clipboard";
        if (m == "type" || m == "type_text") return "os." + m + "(s) types the text";
        if (m == "notify") return "os.notify(title, message) shows a notification";
        if (m == "open") return "os.open(target) hands the target to the desktop";
        if (m == "messagebox") return "os.messagebox(text, title) shows a box";
        if (m == "exit") return "os.exit(code) ends the program";
        if (m == "setenv") return "os.setenv(name, value) sets the variable";
        if (m == "unsetenv") return "os.unsetenv(name) clears the variable";
        if (m == "hideconsolewindow" || m == "showconsolewindow" ||
            m == "minimizeconsolewindow" || m == "minimiseconsolewindow" ||
            m == "maximizeconsolewindow" || m == "maximiseconsolewindow") {
            return "os." + m + "() moves the console window";
        }
        return std::string();
    }

    // valuePosition is not the negation of requireSemicolon: parseThreadJob
    // parses `thread.spawn(os.lock())` with neither, and a job body is a
    // statement to run, not a value to read.
    AstNode parseOsCall(bool requireSemicolon = true, bool valuePosition = false) {
        size_t line = peek().line;
        if (!modules_.hasOs()) {
            throw std::runtime_error("os.* requires #include <std/os> at line " + std::to_string(line));
        }
        if (!match(TokenType::Identifier) || tokens_[pos_ - 1].value != "os") {
            throw std::runtime_error("Expected 'os' at line " + std::to_string(line));
        }
        if (!match(TokenType::Dot)) {
            throw std::runtime_error("Expected '.' at line " + std::to_string(peek().line));
        }
        const Token& methodTok = peek();
        if (methodTok.type != TokenType::Identifier) {
            throw std::runtime_error("Expected os method at line " + std::to_string(methodTok.line));
        }
        std::string method = methodTok.value;
        advance();
        // os.* has no single arity stage to hang this off, so it goes ahead of
        // the per-method branches: every void builtin is covered by one check.
        if (valuePosition) {
            std::string hint = osVoidCallHint(method);
            if (!hint.empty()) {
                throw std::runtime_error(hint + "; you aren't allowed to turn it into a variable at line " +
                                         std::to_string(line));
            }
        }
        if (method == "hideconsolewindow" || method == "showconsolewindow" ||
            method == "minimizeconsolewindow" || method == "minimiseconsolewindow" ||
            method == "maximizeconsolewindow" || method == "maximiseconsolewindow") {
            if (!match(TokenType::LParen) || !match(TokenType::RParen)) {
                throw std::runtime_error("Expected '()' after os." + method + " at line " + std::to_string(peek().line));
            }
            finishOsCall(requireSemicolon, peek().line);
            AstNode::Type nodeType = AstNode::Type::OsHideConsoleWindow;
            if (method == "showconsolewindow") nodeType = AstNode::Type::OsShowConsoleWindow;
            else if (method == "minimizeconsolewindow" || method == "minimiseconsolewindow") nodeType = AstNode::Type::OsMinimizeConsoleWindow;
            else if (method == "maximizeconsolewindow" || method == "maximiseconsolewindow") nodeType = AstNode::Type::OsMaximizeConsoleWindow;
            return {nodeType, "", {}};
        }
        if (method == "lock" || method == "shutdown" || method == "reboot" ||
            method == "suspend" || method == "logout" ||
            method == "mute" || method == "unmute" || method == "toggle_mute") {
            if (!match(TokenType::LParen) || !match(TokenType::RParen)) {
                throw std::runtime_error("Expected '()' after os." + method + " at line " + std::to_string(peek().line));
            }
            finishOsCall(requireSemicolon, peek().line);
            AstNode::Type nodeType = AstNode::Type::OsLock;
            if (method == "shutdown") nodeType = AstNode::Type::OsShutdown;
            else if (method == "reboot") nodeType = AstNode::Type::OsReboot;
            else if (method == "suspend") nodeType = AstNode::Type::OsSuspend;
            else if (method == "logout") nodeType = AstNode::Type::OsLogout;
            else if (method == "mute") nodeType = AstNode::Type::OsMute;
            else if (method == "unmute") nodeType = AstNode::Type::OsUnmute;
            else if (method == "toggle_mute") nodeType = AstNode::Type::OsToggleMute;
            return {nodeType, "", {}};
        }
        if (method == "set_volume" || method == "set_brightness") {
            if (!match(TokenType::LParen)) {
                throw std::runtime_error("Expected '(' after os." + method + " at line " + std::to_string(peek().line));
            }
            AstNode arg = parseValueExpr();
            if (!match(TokenType::RParen)) {
                throw std::runtime_error("Expected ')' after os." + method + "(...) at line " + std::to_string(peek().line));
            }
            finishOsCall(requireSemicolon, peek().line);
            AstNode::Type nodeType = (method == "set_brightness") ? AstNode::Type::OsSetBrightness : AstNode::Type::OsSetVolume;
            return {nodeType, "", {arg}};
        }
        if (method == "get_volume" || method == "get_brightness") {
            if (!match(TokenType::LParen) || !match(TokenType::RParen)) {
                throw std::runtime_error("Expected '()' after os." + method + " at line " + std::to_string(peek().line));
            }
            finishOsCall(requireSemicolon, peek().line);
            AstNode::Type nodeType = (method == "get_brightness") ? AstNode::Type::OsGetBrightness : AstNode::Type::OsGetVolume;
            return {nodeType, "", {}};
        }
        if (method == "clip_set") {
            if (!match(TokenType::LParen)) {
                throw std::runtime_error("Expected '(' after os.clip_set at line " + std::to_string(peek().line));
            }
            AstNode arg = parseValueExpr();
            if (!match(TokenType::RParen)) {
                throw std::runtime_error("Expected ')' after os.clip_set(...) at line " + std::to_string(peek().line));
            }
            finishOsCall(requireSemicolon, peek().line);
            return {AstNode::Type::OsClipSet, "", {arg}};
        }
        if (method == "type" || method == "type_text") {
            if (!match(TokenType::LParen)) {
                throw std::runtime_error("Expected '(' after os." + method + " at line " + std::to_string(peek().line));
            }
            AstNode arg = parseValueExpr();
            if (!match(TokenType::RParen)) {
                throw std::runtime_error("Expected ')' after os." + method + "(...) at line " + std::to_string(peek().line));
            }
            finishOsCall(requireSemicolon, peek().line);
            return {AstNode::Type::OsType, "", {arg}};
        }
        if (method == "clip_get") {
            if (!match(TokenType::LParen) || !match(TokenType::RParen)) {
                throw std::runtime_error("Expected '()' after os.clip_get at line " + std::to_string(peek().line));
            }
            finishOsCall(requireSemicolon, peek().line);
            return {AstNode::Type::OsClipGet, "", {}};
        }
        if (method == "notify") {
            if (!match(TokenType::LParen)) {
                throw std::runtime_error("Expected '(' after os.notify at line " + std::to_string(peek().line));
            }
            AstNode titleArg = parseValueExpr();
            if (!match(TokenType::Comma)) {
                throw std::runtime_error("Expected ',' in os.notify(title, message) at line " + std::to_string(peek().line));
            }
            AstNode msgArg = parseValueExpr();
            if (!match(TokenType::RParen)) {
                throw std::runtime_error("Expected ')' after os.notify(...) at line " + std::to_string(peek().line));
            }
            finishOsCall(requireSemicolon, peek().line);
            return {AstNode::Type::OsNotify, "", {titleArg, msgArg}};
        }
        if (method == "open") {
            if (!match(TokenType::LParen)) {
                throw std::runtime_error("Expected '(' after os.open at line " + std::to_string(peek().line));
            }
            AstNode arg = parseValueExpr();
            if (!match(TokenType::RParen)) {
                throw std::runtime_error("Expected ')' after os.open(...) at line " + std::to_string(peek().line));
            }
            finishOsCall(requireSemicolon, peek().line);
            return {AstNode::Type::OsOpen, "", {arg}};
        }
        if (method == "save") {
            if (!match(TokenType::LParen)) {
                throw std::runtime_error("Expected '(' after os.save at line " + std::to_string(peek().line));
            }
            AstNode pathArg = parseValueExpr();
            if (!match(TokenType::Comma)) {
                throw std::runtime_error("Expected ',' after os.save path at line " + std::to_string(peek().line));
            }
            AstNode dataArg = parseValueExpr();
            if (!match(TokenType::RParen)) {
                throw std::runtime_error("Expected ')' after os.save(...) at line " + std::to_string(peek().line));
            }
            finishOsCall(requireSemicolon, peek().line);
            return {AstNode::Type::OsSave, "", {pathArg, dataArg}};
        }
        if (method == "load" || method == "play") {
            if (!match(TokenType::LParen)) {
                throw std::runtime_error("Expected '(' after os." + method + " at line " + std::to_string(peek().line));
            }
            AstNode arg = parseValueExpr();
            if (!match(TokenType::RParen)) {
                throw std::runtime_error("Expected ')' after os." + method + "(...) at line " + std::to_string(peek().line));
            }
            finishOsCall(requireSemicolon, peek().line);
            return {method == "load" ? AstNode::Type::OsLoad : AstNode::Type::OsPlay, "", {arg}};
        }
        if (method == "spawn" || method == "spawn_wait" || method == "spawn_at") {
            if (!match(TokenType::LParen)) {
                throw std::runtime_error("Expected '(' after os." + method + " at line " + std::to_string(peek().line));
            }
            std::string tag = "";
            if (method == "spawn_wait") tag = "wait";
            else if (method == "spawn_at") tag = "at";
            AstNode node{AstNode::Type::OsSpawn, tag, {}};
            node.children.push_back(parseValueExpr());
            while (match(TokenType::Comma)) {
                node.children.push_back(parseValueExpr());
            }
            if (!match(TokenType::RParen)) {
                throw std::runtime_error("Expected ')' after os." + method + "(...) at line " + std::to_string(peek().line));
            }
            if (node.children.empty()) {
                throw std::runtime_error("os." + method + " requires a program at line " + std::to_string(methodTok.line));
            }
            if (method == "spawn_at" && node.children.size() < 2) {
                throw std::runtime_error("os.spawn_at(cwd, prog [, arg...]) requires a directory and program at line " + std::to_string(methodTok.line));
            }
            finishOsCall(requireSemicolon, peek().line);
            return node;
        }
        if (method == "wait" || method == "kill") {
            if (!match(TokenType::LParen)) {
                throw std::runtime_error("Expected '(' after os." + method + " at line " + std::to_string(peek().line));
            }
            AstNode arg = parseValueExpr();
            if (!match(TokenType::RParen)) {
                throw std::runtime_error("Expected ')' after os." + method + "(...) at line " + std::to_string(peek().line));
            }
            finishOsCall(requireSemicolon, peek().line);
            return {method == "wait" ? AstNode::Type::OsWait : AstNode::Type::OsKill, "", {arg}};
        }
        if (method == "inject" || method == "inject_dll") {
            if (!match(TokenType::LParen)) {
                throw std::runtime_error("Expected '(' after os." + method + " at line " + std::to_string(peek().line));
            }
            AstNode a = parseValueExpr();
            if (!match(TokenType::Comma)) {
                throw std::runtime_error(method == "inject"
                    ? "Expected ',' in os.inject(process, dll) at line " + std::to_string(peek().line)
                    : "Expected ',' after pid in os.inject_dll(pid, path) at line " + std::to_string(peek().line));
            }
            AstNode b = parseValueExpr();
            if (!match(TokenType::RParen)) {
                throw std::runtime_error("Expected ')' after os." + method + "(...) at line " + std::to_string(peek().line));
            }
            finishOsCall(requireSemicolon, peek().line);
            if (method == "inject") {
                return {AstNode::Type::OsInject, "", {a, b}};
            }
            return {AstNode::Type::OsInjectDll, "", {a, b}};
        }
        if (method == "alloc_console" || method == "allocconsole") {
            if (!match(TokenType::LParen) || !match(TokenType::RParen)) {
                throw std::runtime_error("Expected '()' after os." + method + " at line " + std::to_string(peek().line));
            }
            finishOsCall(requireSemicolon, peek().line);
            return {AstNode::Type::OsAllocConsole, "", {}};
        }
        if (method == "total_mem" || method == "avail_mem" || method == "used_mem" || method == "peak_mem" ||
            method == "page_size" ||
            method == "uptime" || method == "shell" || method == "newline" ||
            method == "path_sep" || method == "lang" || method == "isatty" ||
            method == "environ" || method == "env" || method == "config_dir" ||
            method == "cache_dir" || method == "desktop" || method == "endian") {
            if (!match(TokenType::LParen) || !match(TokenType::RParen)) {
                throw std::runtime_error("Expected '()' after os." + method + " at line " + std::to_string(peek().line));
            }
            finishOsCall(requireSemicolon, peek().line);
            std::string tag = method;
            if (method == "env") tag = "environ";
            return {AstNode::Type::OsInfo, tag, {}};
        }
        if (method == "tempdir" || method == "tmpdir" || method == "arch" ||
            method == "cpu_count" || method == "nproc" ||
            method == "executable" || method == "exe" || method == "cwd") {
            if (!match(TokenType::LParen) || !match(TokenType::RParen)) {
                throw std::runtime_error("Expected '()' after os." + method + " at line " + std::to_string(peek().line));
            }
            finishOsCall(requireSemicolon, peek().line);
            AstNode::Type nodeType = AstNode::Type::OsTempDir;
            if (method == "arch") nodeType = AstNode::Type::OsArch;
            else if (method == "cpu_count" || method == "nproc") nodeType = AstNode::Type::OsCpuCount;
            else if (method == "executable" || method == "exe") nodeType = AstNode::Type::OsExecutable;
            else if (method == "cwd") nodeType = AstNode::Type::OsCwd;
            return {nodeType, "", {}};
        }
        if (method == "which" || method == "unsetenv" || method == "chdir") {
            if (!match(TokenType::LParen)) {
                throw std::runtime_error("Expected '(' after os." + method + " at line " + std::to_string(peek().line));
            }
            AstNode arg = parseValueExpr();
            if (!match(TokenType::RParen)) {
                throw std::runtime_error("Expected ')' after os." + method + "(...) at line " + std::to_string(peek().line));
            }
            finishOsCall(requireSemicolon, peek().line);
            AstNode::Type nodeType = AstNode::Type::OsWhich;
            if (method == "unsetenv") nodeType = AstNode::Type::OsUnsetenv;
            else if (method == "chdir") nodeType = AstNode::Type::OsChdir;
            return {nodeType, "", {arg}};
        }
        if (method == "messagebox") {
            if (!match(TokenType::LParen)) {
                throw std::runtime_error("Expected '(' after os.messagebox at line " + std::to_string(peek().line));
            }
            AstNode textArg = parseValueExpr();
            if (!match(TokenType::Comma)) {
                throw std::runtime_error("Expected ',' in os.messagebox(text, title) at line " + std::to_string(peek().line));
            }
            AstNode titleArg = parseValueExpr();
            if (!match(TokenType::RParen)) {
                throw std::runtime_error("Expected ')' at line " + std::to_string(peek().line));
            }
            finishOsCall(requireSemicolon, peek().line);
            AstNode node{AstNode::Type::OsMessageBox, "", {textArg, titleArg}};
            return node;
        }
        if (method == "exit") {
            if (!match(TokenType::LParen)) {
                throw std::runtime_error("Expected '(' after os.exit at line " + std::to_string(peek().line));
            }
            AstNode codeArg = parseValueExpr();
            if (!match(TokenType::RParen)) {
                throw std::runtime_error("Expected ')' after os.exit(...) at line " + std::to_string(peek().line));
            }
            finishOsCall(requireSemicolon, peek().line);
            return {AstNode::Type::OsExit, "", {codeArg}};
        }
        if (method == "setenv") {
            if (!match(TokenType::LParen)) {
                throw std::runtime_error("Expected '(' after os.setenv at line " + std::to_string(peek().line));
            }
            AstNode nameArg = parseValueExpr();
            if (!match(TokenType::Comma)) {
                throw std::runtime_error("Expected ',' in os.setenv(name, value) at line " + std::to_string(peek().line));
            }
            AstNode valueArg = parseValueExpr();
            if (!match(TokenType::RParen)) {
                throw std::runtime_error("Expected ')' after os.setenv(...) at line " + std::to_string(peek().line));
            }
            finishOsCall(requireSemicolon, peek().line);
            return {AstNode::Type::OsSetenv, "", {nameArg, valueArg}};
        }
        if (method == "hostname" || method == "username" || method == "user" || method == "home") {
            if (!match(TokenType::LParen) || !match(TokenType::RParen)) {
                throw std::runtime_error("Expected '()' after os." + method + " at line " + std::to_string(peek().line));
            }
            finishOsCall(requireSemicolon, peek().line);
            if (method == "hostname") return {AstNode::Type::OsHostname, "", {}};
            if (method == "home") return {AstNode::Type::OsHome, "", {}};
            return {AstNode::Type::OsUsername, "", {}};
        }
        if (method == "getprocessid" || method == "getpid" || method == "GetProcessID") {
            if (!match(TokenType::LParen)) {
                throw std::runtime_error("Expected '(' after os." + method + " at line " + std::to_string(peek().line));
            }
            AstNode node{AstNode::Type::OsGetProcessId, "", {}};
            if (peek().type != TokenType::RParen) {
                node.children.push_back(parseValueExpr());
            }
            if (!match(TokenType::RParen)) {
                throw std::runtime_error("Expected ')' after os." + method + " at line " + std::to_string(peek().line));
            }
            finishOsCall(requireSemicolon, peek().line);
            return node;
        }
        if (method != "system") {
            throw std::runtime_error("Unknown os method '" + method + "'" + osSuggest(method) + " at line " + std::to_string(methodTok.line));
        }
        if (!match(TokenType::LParen)) {
            throw std::runtime_error("Expected '(' at line " + std::to_string(peek().line));
        }
        const Token& argTok = peek();
        AstNode result{AstNode::Type::OsSystem, "", {}};
        if (argTok.type == TokenType::String || argTok.type == TokenType::Identifier ||
            argTok.type == TokenType::LParen) {
            result.children.push_back(parseValueExpr());
            result.isVarRef = false;
        } else {
            throw std::runtime_error("Expected string or expression at line " + std::to_string(argTok.line));
        }
        if (!match(TokenType::RParen)) {
            throw std::runtime_error("Expected ')' at line " + std::to_string(peek().line));
        }
        finishOsCall(requireSemicolon, peek().line);
        return result;
    }

    AstNode parseOsSpawn() {
        if (!modules_.hasOs()) {
            throw std::runtime_error("os.spawn requires #include <std/os> at line " + std::to_string(peek().line));
        }
        if (!match(TokenType::Identifier) || tokens_[pos_ - 1].value != "os") {
            throw std::runtime_error("Expected 'os' at line " + std::to_string(peek().line));
        }
        if (!match(TokenType::Dot)) {
            throw std::runtime_error("Expected '.' at line " + std::to_string(peek().line));
        }
        if (!match(TokenType::Identifier) || tokens_[pos_ - 1].value != "spawn") {
            throw std::runtime_error("Expected 'spawn' at line " + std::to_string(peek().line));
        }
        if (!match(TokenType::LParen)) {
            throw std::runtime_error("Expected '(' after os.spawn at line " + std::to_string(peek().line));
        }
        AstNode node{AstNode::Type::OsSpawn, "", {}};
        node.children.push_back(parseValueExpr());
        while (match(TokenType::Comma)) {
            node.children.push_back(parseValueExpr());
        }
        if (!match(TokenType::RParen)) {
            throw std::runtime_error("Expected ')' after os.spawn(...) at line " + std::to_string(peek().line));
        }
        return node;
    }

    AstNode parseOsExec() {
        if (!modules_.hasOs()) {
            throw std::runtime_error("os.system requires #include <std/os> at line " + std::to_string(peek().line));
        }
        if (!match(TokenType::Identifier) || tokens_[pos_ - 1].value != "os") {
            throw std::runtime_error("Expected 'os' at line " + std::to_string(peek().line));
        }
        if (!match(TokenType::Dot)) {
            throw std::runtime_error("Expected '.' at line " + std::to_string(peek().line));
        }
        if (!match(TokenType::Identifier) || tokens_[pos_ - 1].value != "system") {
            throw std::runtime_error("Expected 'system' at line " + std::to_string(peek().line));
        }
        if (!match(TokenType::LParen)) {
            throw std::runtime_error("Expected '(' after os.system at line " + std::to_string(peek().line));
        }
        AstNode cmdArg = parseValueExpr();
        if (!match(TokenType::RParen)) {
            throw std::runtime_error("Expected ')' after os.system(...) at line " + std::to_string(peek().line));
        }
        return {AstNode::Type::OsExec, "", {cmdArg}};
    }

    AstNode parseOsGetenv() {
        size_t line = peek().line;
        if (!modules_.hasOs()) {
            throw std::runtime_error("os.getenv requires #include <std/os> at line " + std::to_string(line));
        }
        if (!match(TokenType::Identifier) || tokens_[pos_ - 1].value != "os") {
            throw std::runtime_error("Expected 'os' at line " + std::to_string(line));
        }
        if (!match(TokenType::Dot)) {
            throw std::runtime_error("Expected '.' at line " + std::to_string(peek().line));
        }
        if (!match(TokenType::Identifier) || tokens_[pos_ - 1].value != "getenv") {
            throw std::runtime_error("Expected 'getenv' at line " + std::to_string(peek().line));
        }
        if (!match(TokenType::LParen)) {
            throw std::runtime_error("Expected '(' at line " + std::to_string(peek().line));
        }
        // os.getenv("HOME") keeps the name in the node; any other name -- a
        // variable, a + chain, a ternary -- is an expression read at run time.
        if (peek().type == TokenType::String && pos_ + 1 < tokens_.size() &&
            tokens_[pos_ + 1].type == TokenType::RParen) {
            advance();
            std::string envName = tokens_[pos_ - 1].value;
            advance();  // ')'
            return {AstNode::Type::OsGetenv, envName, {}};
        }
        AstNode nameArg = parseValueExpr();
        if (!match(TokenType::RParen)) {
            throw std::runtime_error("Expected ')' after os.getenv(name) at line " + std::to_string(peek().line));
        }
        return {AstNode::Type::OsGetenv, "", {nameArg}};
    }

    AstNode parseOsGetVolume() {
        if (!modules_.hasOs()) {
            throw std::runtime_error("os.get_volume requires #include <std/os> at line " + std::to_string(peek().line));
        }
        if (!match(TokenType::Identifier) || tokens_[pos_ - 1].value != "os") {
            throw std::runtime_error("Expected 'os' at line " + std::to_string(peek().line));
        }
        if (!match(TokenType::Dot)) {
            throw std::runtime_error("Expected '.' at line " + std::to_string(peek().line));
        }
        if (!match(TokenType::Identifier) || tokens_[pos_ - 1].value != "get_volume") {
            throw std::runtime_error("Expected 'get_volume' at line " + std::to_string(peek().line));
        }
        if (!match(TokenType::LParen) || !match(TokenType::RParen)) {
            throw std::runtime_error("Expected '()' after get_volume at line " + std::to_string(peek().line));
        }
        return {AstNode::Type::OsGetVolume, "", {}};
    }

    AstNode parseOsGetBrightness() {
        if (!modules_.hasOs()) {
            throw std::runtime_error("os.get_brightness requires #include <std/os> at line " + std::to_string(peek().line));
        }
        if (!match(TokenType::Identifier) || tokens_[pos_ - 1].value != "os") {
            throw std::runtime_error("Expected 'os' at line " + std::to_string(peek().line));
        }
        if (!match(TokenType::Dot)) {
            throw std::runtime_error("Expected '.' at line " + std::to_string(peek().line));
        }
        if (!match(TokenType::Identifier) || tokens_[pos_ - 1].value != "get_brightness") {
            throw std::runtime_error("Expected 'get_brightness' at line " + std::to_string(peek().line));
        }
        if (!match(TokenType::LParen) || !match(TokenType::RParen)) {
            throw std::runtime_error("Expected '()' after get_brightness at line " + std::to_string(peek().line));
        }
        return {AstNode::Type::OsGetBrightness, "", {}};
    }

    AstNode parseOsClipGet() {
        if (!modules_.hasOs()) {
            throw std::runtime_error("os.clip_get requires #include <std/os> at line " + std::to_string(peek().line));
        }
        if (!match(TokenType::Identifier) || tokens_[pos_ - 1].value != "os") {
            throw std::runtime_error("Expected 'os' at line " + std::to_string(peek().line));
        }
        if (!match(TokenType::Dot)) {
            throw std::runtime_error("Expected '.' at line " + std::to_string(peek().line));
        }
        if (!match(TokenType::Identifier) || tokens_[pos_ - 1].value != "clip_get") {
            throw std::runtime_error("Expected 'clip_get' at line " + std::to_string(peek().line));
        }
        if (!match(TokenType::LParen) || !match(TokenType::RParen)) {
            throw std::runtime_error("Expected '()' after clip_get at line " + std::to_string(peek().line));
        }
        return {AstNode::Type::OsClipGet, "", {}};
    }

    AstNode parseOsPlatform() {
        if (!modules_.hasOs()) {
            throw std::runtime_error("os.platform requires #include <std/os> at line " + std::to_string(peek().line));
        }
        if (!match(TokenType::Identifier) || tokens_[pos_ - 1].value != "os") {
            throw std::runtime_error("Expected 'os' at line " + std::to_string(peek().line));
        }
        if (!match(TokenType::Dot)) {
            throw std::runtime_error("Expected '.' at line " + std::to_string(peek().line));
        }
        if (!match(TokenType::Identifier) || tokens_[pos_ - 1].value != "platform") {
            throw std::runtime_error("Expected 'platform' at line " + std::to_string(peek().line));
        }
        if (!match(TokenType::LParen) || !match(TokenType::RParen)) {
            throw std::runtime_error("Expected '()' after platform at line " + std::to_string(peek().line));
        }
        return {AstNode::Type::OsPlatform, "", {}};
    }

    AstNode parseOsExeDir() {
        if (!modules_.hasOs()) {
            throw std::runtime_error("os.exe_dir requires #include <std/os> at line " + std::to_string(peek().line));
        }
        if (!match(TokenType::Identifier) || tokens_[pos_ - 1].value != "os") {
            throw std::runtime_error("Expected 'os' at line " + std::to_string(peek().line));
        }
        if (!match(TokenType::Dot)) {
            throw std::runtime_error("Expected '.' at line " + std::to_string(peek().line));
        }
        if (!match(TokenType::Identifier) || tokens_[pos_ - 1].value != "exe_dir") {
            throw std::runtime_error("Expected 'exe_dir' at line " + std::to_string(peek().line));
        }
        if (!match(TokenType::LParen) || !match(TokenType::RParen)) {
            throw std::runtime_error("Expected '()' after exe_dir at line " + std::to_string(peek().line));
        }
        return {AstNode::Type::OsExeDir, "", {}};
    }

    AstNode parseOsLocalIp() {
        if (!modules_.hasOs()) {
            throw std::runtime_error("os.local_ip requires #include <std/os> at line " + std::to_string(peek().line));
        }
        pos_ += 3;  // os . local_ip
        if (!match(TokenType::LParen) || !match(TokenType::RParen)) {
            throw std::runtime_error("Expected '()' after os.local_ip at line " + std::to_string(peek().line));
        }
        return {AstNode::Type::OsLocalIp, "", {}};
    }

    AstNode parseOsHostname() {
        if (!modules_.hasOs()) {
            throw std::runtime_error("os.hostname requires #include <std/os> at line " + std::to_string(peek().line));
        }
        if (!match(TokenType::Identifier) || tokens_[pos_ - 1].value != "os") {
            throw std::runtime_error("Expected 'os' at line " + std::to_string(peek().line));
        }
        if (!match(TokenType::Dot) || !match(TokenType::Identifier) || tokens_[pos_ - 1].value != "hostname") {
            throw std::runtime_error("Expected os.hostname at line " + std::to_string(peek().line));
        }
        if (!match(TokenType::LParen) || !match(TokenType::RParen)) {
            throw std::runtime_error("Expected '()' after os.hostname at line " + std::to_string(peek().line));
        }
        return {AstNode::Type::OsHostname, "", {}};
    }

    AstNode parseOsUsername() {
        if (!modules_.hasOs()) {
            throw std::runtime_error("os.username requires #include <std/os> at line " + std::to_string(peek().line));
        }
        if (!match(TokenType::Identifier) || tokens_[pos_ - 1].value != "os") {
            throw std::runtime_error("Expected 'os' at line " + std::to_string(peek().line));
        }
        if (!match(TokenType::Dot) || !match(TokenType::Identifier) ||
            (tokens_[pos_ - 1].value != "username" && tokens_[pos_ - 1].value != "user")) {
            throw std::runtime_error("Expected os.username at line " + std::to_string(peek().line));
        }
        if (!match(TokenType::LParen) || !match(TokenType::RParen)) {
            throw std::runtime_error("Expected '()' after os.username at line " + std::to_string(peek().line));
        }
        return {AstNode::Type::OsUsername, "", {}};
    }

    AstNode parseOsHome() {
        if (!modules_.hasOs()) {
            throw std::runtime_error("os.home requires #include <std/os> at line " + std::to_string(peek().line));
        }
        if (!match(TokenType::Identifier) || tokens_[pos_ - 1].value != "os") {
            throw std::runtime_error("Expected 'os' at line " + std::to_string(peek().line));
        }
        if (!match(TokenType::Dot) || !match(TokenType::Identifier) || tokens_[pos_ - 1].value != "home") {
            throw std::runtime_error("Expected os.home at line " + std::to_string(peek().line));
        }
        if (!match(TokenType::LParen) || !match(TokenType::RParen)) {
            throw std::runtime_error("Expected '()' after os.home at line " + std::to_string(peek().line));
        }
        return {AstNode::Type::OsHome, "", {}};
    }

    AstNode parseOsGetProcessId() {
        if (!modules_.hasOs()) {
            throw std::runtime_error("os.getprocessid requires #include <std/os> at line " + std::to_string(peek().line));
        }
        if (!match(TokenType::Identifier) || tokens_[pos_ - 1].value != "os") {
            throw std::runtime_error("Expected 'os' at line " + std::to_string(peek().line));
        }
        if (!match(TokenType::Dot)) {
            throw std::runtime_error("Expected '.' at line " + std::to_string(peek().line));
        }
        if (!match(TokenType::Identifier)) {
            throw std::runtime_error("Expected 'getprocessid' at line " + std::to_string(peek().line));
        }
        std::string method = tokens_[pos_ - 1].value;
        if (method != "getprocessid" && method != "getpid" && method != "GetProcessID") {
            throw std::runtime_error("Expected 'getprocessid' at line " + std::to_string(peek().line));
        }
        if (!match(TokenType::LParen)) {
            throw std::runtime_error("Expected '(' after os." + method + " at line " + std::to_string(peek().line));
        }
        AstNode node{AstNode::Type::OsGetProcessId, "", {}};
        if (peek().type != TokenType::RParen) {
            node.children.push_back(parseValueExpr());
        }
        if (!match(TokenType::RParen)) {
            throw std::runtime_error("Expected ')' after os." + method + " at line " + std::to_string(peek().line));
        }
        return node;
    }

    AstNode parseOsGetProcessIdBareExpr() {
        size_t line = peek().line;
        if (!modules_.hasOs()) {
            throw std::runtime_error("getprocessid requires #include <std/os> at line " + std::to_string(line));
        }
        if (!match(TokenType::Identifier)) {
            throw std::runtime_error("Expected 'getprocessid' at line " + std::to_string(peek().line));
        }
        std::string method = tokens_[pos_ - 1].value;
        if (method != "getprocessid" && method != "getpid") {
            throw std::runtime_error("Expected 'getprocessid' at line " + std::to_string(peek().line));
        }
        if (!match(TokenType::LParen)) {
            throw std::runtime_error("Expected '(' after " + method + " at line " + std::to_string(peek().line));
        }
        AstNode node{AstNode::Type::OsGetProcessId, "", {}};
        if (peek().type != TokenType::RParen) {
            node.children.push_back(parseValueExpr());
        }
        if (!match(TokenType::RParen)) {
            throw std::runtime_error("Expected ')' after " + method + " at line " + std::to_string(peek().line));
        }
        return node;
    }

    AstNode parseOsGetProcessIdBareStmt() {
        AstNode node = parseOsGetProcessIdBareExpr();
        if (!match(TokenType::Semicolon)) {
            throw std::runtime_error("Expected ';' at line " + std::to_string(peek().line));
        }
        return node;
    }

    AstNode parseOsGrepKeys() {
        if (!modules_.hasOs()) {
            throw std::runtime_error("os.grepkeys requires #include <std/os> at line " + std::to_string(peek().line));
        }
        if (!match(TokenType::Identifier) || tokens_[pos_ - 1].value != "os") {
            throw std::runtime_error("Expected 'os' at line " + std::to_string(peek().line));
        }
        if (!match(TokenType::Dot)) {
            throw std::runtime_error("Expected '.' at line " + std::to_string(peek().line));
        }
        if (!match(TokenType::Identifier)) {
            throw std::runtime_error("Expected 'grepkeys' or 'getkey' at line " + std::to_string(peek().line));
        }
        std::string method = tokens_[pos_ - 1].value;
        if (method != "grepkeys" && method != "getkey") {
            throw std::runtime_error("Expected 'grepkeys' or 'getkey' at line " + std::to_string(peek().line));
        }
        if (!match(TokenType::LParen) || !match(TokenType::RParen)) {
            throw std::runtime_error("Expected '()' after os." + method + " at line " + std::to_string(peek().line));
        }
        return {AstNode::Type::OsGrepKeys, "", {}};
    }

    AstNode parseOsKeyPressed() {
        if (!modules_.hasOs()) {
            throw std::runtime_error("os.keypressed requires #include <std/os> at line " + std::to_string(peek().line));
        }
        if (!match(TokenType::Identifier) || tokens_[pos_ - 1].value != "os") {
            throw std::runtime_error("Expected 'os' at line " + std::to_string(peek().line));
        }
        if (!match(TokenType::Dot)) {
            throw std::runtime_error("Expected '.' at line " + std::to_string(peek().line));
        }
        if (!match(TokenType::Identifier) || tokens_[pos_ - 1].value != "keypressed") {
            throw std::runtime_error("Expected 'keypressed' at line " + std::to_string(peek().line));
        }
        if (!match(TokenType::LParen) || !match(TokenType::RParen)) {
            throw std::runtime_error("Expected '()' after os.keypressed at line " + std::to_string(peek().line));
        }
        return {AstNode::Type::OsKeyPressed, "", {}};
    }

    AstNode parseIoReadlnExpr() {
        size_t line = peek().line;
        if (!modules_.hasIo()) {
            throw std::runtime_error("io.readln requires #include <std/io> at line " + std::to_string(line));
        }
        if (!match(TokenType::Identifier) || tokens_[pos_ - 1].value != "io") {
            throw std::runtime_error("Expected 'io' at line " + std::to_string(peek().line));
        }
        if (!match(TokenType::Dot)) {
            throw std::runtime_error("Expected '.' at line " + std::to_string(peek().line));
        }
        if (!match(TokenType::Identifier) || tokens_[pos_ - 1].value != "readln") {
            throw std::runtime_error("Expected io.readln at line " + std::to_string(peek().line));
        }
        if (!match(TokenType::LParen) || !match(TokenType::RParen)) {
            throw std::runtime_error("Expected '()' after readln at line " + std::to_string(peek().line));
        }
        return {AstNode::Type::IoReadln, "", {}};
    }

    // io.eof(): true once io.readln() has found no more input to read.
    AstNode parseIoEofExpr() {
        size_t line = peek().line;
        if (!modules_.hasIo()) {
            throw std::runtime_error("io.eof requires #include <std/io> at line " + std::to_string(line));
        }
        advance();  // io
        advance();  // .
        advance();  // eof
        if (!match(TokenType::LParen) || !match(TokenType::RParen)) {
            throw std::runtime_error("io.eof() takes no arguments at line " + std::to_string(line));
        }
        return {AstNode::Type::IoEof, "", {}};
    }

    // Same codegen as io.to_int(io.readln()) — one line without a temporary string binding.
    AstNode parseIoReadIntExpr() {
        size_t line = peek().line;
        if (!modules_.hasIo()) {
            throw std::runtime_error("io.read_int requires #include <std/io> at line " + std::to_string(line));
        }
        if (!match(TokenType::Identifier) || tokens_[pos_ - 1].value != "io") {
            throw std::runtime_error("Expected 'io' at line " + std::to_string(peek().line));
        }
        if (!match(TokenType::Dot)) {
            throw std::runtime_error("Expected '.' at line " + std::to_string(peek().line));
        }
        if (!match(TokenType::Identifier) || tokens_[pos_ - 1].value != "read_int") {
            throw std::runtime_error("Expected io.read_int at line " + std::to_string(peek().line));
        }
        if (!match(TokenType::LParen) || !match(TokenType::RParen)) {
            throw std::runtime_error("Expected '()' after read_int at line " + std::to_string(peek().line));
        }
        AstNode inner{AstNode::Type::IoReadln, "", {}};
        return {AstNode::Type::IoToInt, "", {std::move(inner)}};
    }

    AstNode parseIoGetlineExpr() {
        size_t line = peek().line;
        if (!modules_.hasIo()) {
            throw std::runtime_error("io.getline requires #include <std/io> at line " + std::to_string(line));
        }
        if (!match(TokenType::Identifier) || tokens_[pos_ - 1].value != "io") {
            throw std::runtime_error("Expected 'io' at line " + std::to_string(peek().line));
        }
        if (!match(TokenType::Dot)) {
            throw std::runtime_error("Expected '.' at line " + std::to_string(peek().line));
        }
        if (!match(TokenType::Identifier) || tokens_[pos_ - 1].value != "getline") {
            throw std::runtime_error("Expected io.getline at line " + std::to_string(peek().line));
        }
        if (!match(TokenType::LParen)) {
            throw std::runtime_error("Expected '(' after getline at line " + std::to_string(peek().line));
        }
        AstNode sourceArg = parseValueExpr();
        AstNode node{AstNode::Type::IoGetline, "", {}};
        node.children.push_back(sourceArg);
        if (match(TokenType::Comma)) {
            node.children.push_back(parseValueExpr());
        }
        if (!match(TokenType::RParen)) {
            throw std::runtime_error("Expected ')' after io.getline(...) at line " + std::to_string(peek().line));
        }
        return node;
    }

    // io.to_int, and its three relatives: io.to_float, and io.parse_int /
    // io.parse_float, which answer a Result so a failed parse is not a 0.
    // One node, the method in its value ("" for to_int, as it always was).
    AstNode parseIoToIntExpr() {
        size_t line = peek().line;
        const std::string which = (pos_ + 2 < tokens_.size()) ? tokens_[pos_ + 2].value : std::string("to_int");
        if (!modules_.hasIo()) {
            throw std::runtime_error("io." + which + " requires #include <std/io> at line " + std::to_string(line));
        }
        if (!match(TokenType::Identifier) || tokens_[pos_ - 1].value != "io") {
            throw std::runtime_error("Expected 'io' at line " + std::to_string(peek().line));
        }
        if (!match(TokenType::Dot)) {
            throw std::runtime_error("Expected '.' at line " + std::to_string(peek().line));
        }
        if (!match(TokenType::Identifier) || tokens_[pos_ - 1].value != which) {
            throw std::runtime_error("Expected io." + which + " at line " + std::to_string(peek().line));
        }
        if (!match(TokenType::LParen)) {
            throw std::runtime_error("Expected '(' at line " + std::to_string(peek().line));
        }
        AstNode arg;
        if (peek().type == TokenType::RParen) {
            arg = {AstNode::Type::ExprStringLiteral, "", {}};
        } else {
            arg = parseValueExpr();
        }
        if (!match(TokenType::RParen)) {
            throw std::runtime_error("Expected ')' at line " + std::to_string(peek().line));
        }
        return {AstNode::Type::IoToInt, which == "to_int" ? std::string() : which, {arg}};
    }

    AstNode parseIoTrimExpr() {
        size_t line = peek().line;
        if (!modules_.hasIo()) {
            throw std::runtime_error("io.trim requires #include <std/io> at line " + std::to_string(line));
        }
        if (!match(TokenType::Identifier) || tokens_[pos_ - 1].value != "io") {
            throw std::runtime_error("Expected 'io' at line " + std::to_string(peek().line));
        }
        if (!match(TokenType::Dot)) {
            throw std::runtime_error("Expected '.' at line " + std::to_string(peek().line));
        }
        if (!match(TokenType::Identifier) || tokens_[pos_ - 1].value != "trim") {
            throw std::runtime_error("Expected io.trim at line " + std::to_string(peek().line));
        }
        if (!match(TokenType::LParen)) {
            throw std::runtime_error("Expected '(' after trim at line " + std::to_string(peek().line));
        }
        AstNode arg = parseValueExpr();
        AstNode node{AstNode::Type::ExprTrim, "", {arg}};
        if (match(TokenType::Comma)) {
            node.children.push_back(parseValueExpr());
        }
        if (!match(TokenType::RParen)) {
            throw std::runtime_error("Expected ')' after io.trim(...) at line " + std::to_string(peek().line));
        }
        return node;
    }

    static std::string canonicalizeFileMethod(const std::string& method) {
        if (method == "delete") return "remove";
        if (method == "move") return "rename";
        if (method == "listdir") return "list";
        if (method == "name") return "basename";
        if (method == "parent") return "dirname";
        return method;
    }

    static std::string fileSuggest(const std::string& m) {
        NexaSuggest near(m, "file.");
        near.considerList("read, write, write_at, append, exists, mkdir, remove, remove_all, rename, copy, list, isdir, "
                          "isfile, size, cwd, chdir, abspath, join, dirname, basename, extension, stem, modified, "
                          "lines, walk");
        return near.text();
    }

    static bool isLegacyFileMethod(const std::string& method) {
        return method == "read" || method == "write" || method == "append" || method == "exists" || method == "mkdir";
    }

    static bool isExtendedFileMethod(const std::string& method) {
        static const std::set<std::string> m = {
            "remove", "remove_all", "rename", "copy", "list",
            "isdir", "isfile", "size", "cwd", "chdir",
            "abspath", "join", "dirname", "basename", "extension",
            "stem", "modified", "lines", "walk", "write_at"
        };
        return m.count(method) > 0;
    }

    // file.write_at(path, data, offset): the two arguments after the path.
    void parseFileWriteAtRest(AstNode& node) {
        for (int i = 0; i < 2; ++i) {
            if (!match(TokenType::Comma)) {
                throw std::runtime_error("Expected ',' in file.write_at(path, data, offset) at line " +
                                         std::to_string(peek().line));
            }
            node.children.push_back(parseValueExpr());
        }
    }

    AstNode parseFileExpr() {
        size_t line = peek().line;
        if (!modules_.hasFile()) {
            throw std::runtime_error("file.* requires #include <std/file> at line " + std::to_string(line));
        }
        if (!match(TokenType::Identifier) || tokens_[pos_ - 1].value != "file") {
            throw std::runtime_error("Expected 'file' at line " + std::to_string(line));
        }
        if (!match(TokenType::Dot)) {
            throw std::runtime_error("Expected '.' at line " + std::to_string(peek().line));
        }
        const Token& methodTok = peek();
        // `delete` is a keyword, but after `file.` it can only be the method
        // (file.remove's other name), as with http.delete.
        if (methodTok.type != TokenType::Identifier && methodTok.type != TokenType::Delete) {
            throw std::runtime_error("Expected file method at line " + std::to_string(methodTok.line));
        }
        std::string method = canonicalizeFileMethod(methodTok.type == TokenType::Delete ? std::string("delete") : methodTok.value);
        advance();
        if (!isLegacyFileMethod(method) && !isExtendedFileMethod(method)) {
            throw std::runtime_error("Unknown file method 'file." + methodTok.value + "'" + fileSuggest(methodTok.value) + " at line " + std::to_string(methodTok.line));
        }
        if (!match(TokenType::LParen)) {
            throw std::runtime_error("Expected '(' after file." + method + " at line " + std::to_string(peek().line));
        }
        AstNode node;
        if (method == "read") {
            node = {AstNode::Type::FileRead, "", {}};
        } else if (method == "write") {
            node = {AstNode::Type::FileWrite, "", {}};
        } else if (method == "append") {
            node = {AstNode::Type::FileAppend, "", {}};
        } else if (method == "exists") {
            node = {AstNode::Type::FileExists, "", {}};
        } else if (method == "mkdir") {
            node = {AstNode::Type::FileMkdir, "", {}};
        } else {
            node = {AstNode::Type::FileCall, method, {}};
        }
        if (method == "cwd") {
            if (!match(TokenType::RParen)) {
                throw std::runtime_error("Expected ')' after file.cwd() at line " + std::to_string(peek().line));
            }
            return node;
        }
        node.children.push_back(parseValueExpr());
        if (method == "write" || method == "append" ||
            method == "rename" || method == "copy" || method == "join") {
            if (!match(TokenType::Comma)) {
                throw std::runtime_error("Expected ',' in file." + method + "(a, b) at line " + std::to_string(peek().line));
            }
            node.children.push_back(parseValueExpr());
        }
        if (method == "write_at") parseFileWriteAtRest(node);
        if (!match(TokenType::RParen)) {
            throw std::runtime_error("Expected ')' after file." + method + "(...) at line " + std::to_string(peek().line));
        }
        return node;
    }

    AstNode parseFileCall() {
        size_t line = peek().line;
        if (!modules_.hasFile()) {
            throw std::runtime_error("file.* requires #include <std/file> at line " + std::to_string(line));
        }
        if (!match(TokenType::Identifier) || tokens_[pos_ - 1].value != "file") {
            throw std::runtime_error("Expected 'file' at line " + std::to_string(line));
        }
        if (!match(TokenType::Dot)) {
            throw std::runtime_error("Expected '.' at line " + std::to_string(peek().line));
        }
        const Token& methodTok = peek();
        // `delete` is a keyword, but after `file.` it can only be the method
        // (file.remove's other name), as with http.delete.
        if (methodTok.type != TokenType::Identifier && methodTok.type != TokenType::Delete) {
            throw std::runtime_error("Expected file method at line " + std::to_string(methodTok.line));
        }
        std::string method = canonicalizeFileMethod(methodTok.type == TokenType::Delete ? std::string("delete") : methodTok.value);
        if (!isLegacyFileMethod(method) && !isExtendedFileMethod(method)) {
            throw std::runtime_error("Unknown file method 'file." + methodTok.value + "'" + fileSuggest(methodTok.value) + " at line " + std::to_string(methodTok.line));
        }
        advance();
        if (!match(TokenType::LParen)) {
            throw std::runtime_error("Expected '(' at line " + std::to_string(peek().line));
        }
        AstNode node;
        if (method == "read") {
            node = {AstNode::Type::FileRead, "", {}};
        } else if (method == "write") {
            node = {AstNode::Type::FileWrite, "", {}};
        } else if (method == "append") {
            node = {AstNode::Type::FileAppend, "", {}};
        } else if (method == "exists") {
            node = {AstNode::Type::FileExists, "", {}};
        } else if (method == "mkdir") {
            node = {AstNode::Type::FileMkdir, "", {}};
        } else {
            node = {AstNode::Type::FileCall, method, {}};
        }
        if (method != "cwd") {
            node.children.push_back(parseValueExpr());
            if (method == "write" || method == "append" || method == "rename" || method == "copy" || method == "join") {
                if (!match(TokenType::Comma)) {
                    throw std::runtime_error("Expected ',' in file." + method + "(...) at line " + std::to_string(peek().line));
                }
                node.children.push_back(parseValueExpr());
            }
            if (method == "write_at") parseFileWriteAtRest(node);
        }
        if (!match(TokenType::RParen)) {
            throw std::runtime_error("Expected ')' at line " + std::to_string(peek().line));
        }
        if (!match(TokenType::Semicolon)) {
            throw std::runtime_error("Expected ';' at line " + std::to_string(peek().line));
        }
        return node;
    }

    AstNode parseRandomInt() {
        if (!modules_.hasRandom()) {
            throw std::runtime_error("random.int requires #include <std/random> at line " + std::to_string(peek().line));
        }
        if (!match(TokenType::Identifier) || tokens_[pos_ - 1].value != "random") {
            throw std::runtime_error("Expected 'random' at line " + std::to_string(peek().line));
        }
        if (!match(TokenType::Dot)) {
            throw std::runtime_error("Expected '.' at line " + std::to_string(peek().line));
        }
        if (!match(TokenType::Identifier) || tokens_[pos_ - 1].value != "int") {
            throw std::runtime_error("Expected random.int at line " + std::to_string(peek().line));
        }
        if (!match(TokenType::LParen)) {
            throw std::runtime_error("Expected '(' at line " + std::to_string(peek().line));
        }
        AstNode minArg = parseValueExpr();
        if (!match(TokenType::Comma)) {
            throw std::runtime_error("Expected ',' in random.int(min, max) at line " + std::to_string(peek().line));
        }
        AstNode maxArg = parseValueExpr();
        if (!match(TokenType::RParen)) {
            throw std::runtime_error("Expected ')' at line " + std::to_string(peek().line));
        }
        return {AstNode::Type::RandomInt, "", {minArg, maxArg}};
    }

    static bool isRandomValueMethod(const std::string& m) {
        return m == "float" || m == "bool" || m == "chance" || m == "choice";
    }

    // random.choice and random.shuffle take the list itself, not a copy of it:
    // a variable, a field or an element. choice reads it twice (its length,
    // then the element), so an expression that built a list would build two.
    static bool isRandomListOperand(const AstNode& e) {
        return e.type == AstNode::Type::ExprVarRef || e.type == AstNode::Type::ExprMember ||
               e.type == AstNode::Type::ExprArrayIndex;
    }

    // random.float() / random.float(min, max) / random.bool() / random.chance(p)
    // / random.choice(list), as values.
    AstNode parseRandomExpr() {
        size_t line = peek().line;
        if (!modules_.hasRandom()) {
            throw std::runtime_error("random.* requires #include <std/random> at line " + std::to_string(line));
        }
        advance();  // random
        advance();  // .
        const std::string method = peek().value;
        advance();
        if (!match(TokenType::LParen)) {
            throw std::runtime_error("Expected '(' after random." + method + " at line " + std::to_string(peek().line));
        }
        AstNode node{AstNode::Type::RandomCall, method, {}};
        if (method == "float") {
            if (peek().type != TokenType::RParen) {
                node.children.push_back(parseValueExpr());
                if (!match(TokenType::Comma)) {
                    throw std::runtime_error("random.float() gives 0 up to 1, random.float(min, max) a range: "
                                             "expected ',' at line " + std::to_string(peek().line));
                }
                node.children.push_back(parseValueExpr());
            }
        } else if (method == "chance") {
            node.children.push_back(parseValueExpr());
        } else if (method == "choice") {
            node.children.push_back(parseValueExpr());
            if (!isRandomListOperand(node.children[0])) {
                throw std::runtime_error("random.choice(list) takes a list variable or field at line " +
                                         std::to_string(line) + "; put the list in a let first");
            }
        }
        if (!match(TokenType::RParen)) {
            throw std::runtime_error("Expected ')' after random." + method + " arguments at line " +
                                     std::to_string(peek().line));
        }
        if (method == "choice") {
            // list[a random index]: an index expression, so the element's type
            // is the list's, the way it is for list[0].
            AstNode indexed{AstNode::Type::ExprArrayIndex, "", {}};
            AstNode list = node.children[0];
            node.value = "index";
            indexed.children.push_back(std::move(list));
            indexed.children.push_back(std::move(node));
            return indexed;
        }
        return node;
    }

    AstNode parseMathCall() {
        size_t line = peek().line;
        if (!modules_.hasMath()) {
            throw std::runtime_error("math.* requires #include <std/math> at line " + std::to_string(line));
        }
        if (!match(TokenType::Identifier) || tokens_[pos_ - 1].value != "math") {
            throw std::runtime_error("Expected 'math' at line " + std::to_string(line));
        }
        if (!match(TokenType::Dot)) {
            throw std::runtime_error("Expected '.' at line " + std::to_string(peek().line));
        }
        const Token& methodTok = peek();
        if (methodTok.type != TokenType::Identifier) {
            throw std::runtime_error("Expected math function name at line " + std::to_string(methodTok.line));
        }
        std::string method = methodTok.value;
        advance();
        AstNode node{AstNode::Type::MathCall, method, {}};
        // Constants: math.pi, math.e (no call parentheses)
        if (method == "pi" || method == "e" || method == "tau" || method == "inf") {
            return node;
        }
        // One-argument functions
        static const std::set<std::string> oneArg = {
            "abs", "sqrt", "floor", "ceil", "round",
            "sin", "cos", "tan", "log", "log10", "exp",
            "asin", "acos", "atan", "sinh", "cosh", "tanh", "log2", "cbrt", "trunc", "sign", "deg", "rad"
        };
        // Two-argument functions
        static const std::set<std::string> twoArg = {"pow", "min", "max", "atan2", "hypot", "mod"};
        // Three-argument functions
        static const std::set<std::string> threeArg = {"clamp", "lerp"};
        const bool isThree = threeArg.find(method) != threeArg.end();
        if (oneArg.find(method) == oneArg.end() && twoArg.find(method) == twoArg.end() && !isThree) {
            throw std::runtime_error(nexaSuggestFromUse("Unknown math function 'math." + method +
                "' at line " + std::to_string(methodTok.line) +
                " (use abs, sign, min, max, clamp, lerp, pow, sqrt, cbrt, hypot, exp, log, log2, log10, floor, "
                "ceil, round, trunc, mod, sin, cos, tan, asin, acos, atan, atan2, sinh, cosh, tanh, deg, rad, "
                "pi, tau, e, inf)", method, "math."));
        }
        if (!match(TokenType::LParen)) {
            throw std::runtime_error("Expected '(' after math." + method + " at line " + std::to_string(peek().line));
        }
        node.children.push_back(parseValueExpr());
        if (twoArg.find(method) != twoArg.end()) {
            if (!match(TokenType::Comma)) {
                throw std::runtime_error("Expected ',' in math." + method + "(a, b) at line " + std::to_string(peek().line));
            }
            node.children.push_back(parseValueExpr());
        }
        if (isThree) {
            for (int k = 0; k < 2; k++) {
                if (!match(TokenType::Comma)) {
                    throw std::runtime_error("Expected ',' in math." + method +
                                             (method == "clamp" ? "(x, low, high)" : "(a, b, t)") + " at line " +
                                             std::to_string(peek().line));
                }
                node.children.push_back(parseValueExpr());
            }
        }
        if (!match(TokenType::RParen)) {
            throw std::runtime_error("Expected ')' after math." + method + " arguments at line " + std::to_string(peek().line));
        }
        return node;
    }

    AstNode parsePhysicsCall() {
        size_t line = peek().line;
        if (!modules_.hasPhysics()) {
            throw std::runtime_error("physics.* requires #include <std/physics> at line " + std::to_string(line));
        }
        if (!match(TokenType::Identifier) || tokens_[pos_ - 1].value != "physics") {
            throw std::runtime_error("Expected 'physics' at line " + std::to_string(line));
        }
        if (!match(TokenType::Dot)) {
            throw std::runtime_error("Expected '.' at line " + std::to_string(peek().line));
        }
        const Token& methodTok = peek();
        if (methodTok.type != TokenType::Identifier) {
            throw std::runtime_error("Expected physics function name at line " + std::to_string(methodTok.line));
        }
        std::string method = methodTok.value;
        advance();
        struct Spec { const char* name; int argc; };
        static const Spec specs[] = {
            {"overlap_spheres", 8}, {"overlap_boxes", 12}, {"overlap_sphere_box", 10},
            {"overlap_sphere_capsule", 11},
            {"ray_sphere", 10}, {"ray_box", 12}, {"ray_capsule", 13},
            {"hx", 0}, {"hy", 0}, {"hz", 0}, {"nx", 0}, {"ny", 0}, {"nz", 0},
            {"sphere", 4}, {"box", 6}, {"capsule", 7}, {"mesh", 5},
            {"ray_mesh", 11},
            {"squishy", 1}, {"soft", 2}, {"squash", 1}, {"snx", 1}, {"sny", 1}, {"snz", 1},
            {"cloth", 8}, {"pin", 3}, {"unpin", 3}, {"wind", 3},
            {"cx", 3}, {"cy", 3}, {"cz", 3},
            {"mass", 2}, {"bounce", 2}, {"velocity", 4}, {"set", 4}, {"remove", 1},
            {"gravity", 3}, {"step", 1},
            {"x", 1}, {"y", 1}, {"z", 1}, {"vx", 1}, {"vy", 1}, {"vz", 1},
            {"x1", 1}, {"y1", 1}, {"z1", 1}, {"x2", 1}, {"y2", 1}, {"z2", 1},
        };
        const Spec* spec = nullptr;
        for (const Spec& s : specs) {
            if (method == s.name) { spec = &s; break; }
        }
        if (!spec) {
            NexaSuggest near(method, "physics.");
            for (const Spec& s : specs) near.consider(s.name);
            throw std::runtime_error("Unknown physics function 'physics." + method +
                "'" + near.text() + " at line " + std::to_string(methodTok.line));
        }
        AstNode node{AstNode::Type::PhysicsCall, method, {}};
        if (!match(TokenType::LParen)) {
            throw std::runtime_error("Expected '(' after physics." + method + " at line " + std::to_string(peek().line));
        }
        for (int i = 0; i < spec->argc; i++) {
            if (i > 0 && !match(TokenType::Comma)) {
                throw std::runtime_error("Expected ',' in physics." + method + " at line " + std::to_string(peek().line));
            }
            node.children.push_back(parseValueExpr());
        }
        if (!match(TokenType::RParen)) {
            throw std::runtime_error("Expected ')' after physics." + method + " at line " + std::to_string(peek().line));
        }
        return node;
    }

    AstNode parseCryptoCall() {
        size_t line = peek().line;
        if (!modules_.hasCrypto()) {
            throw std::runtime_error("crypto.* requires #include <std/crypto> at line " + std::to_string(line));
        }
        if (!match(TokenType::Identifier) || tokens_[pos_ - 1].value != "crypto") {
            throw std::runtime_error("Expected 'crypto' at line " + std::to_string(line));
        }
        if (!match(TokenType::Dot)) {
            throw std::runtime_error("Expected '.' at line " + std::to_string(peek().line));
        }
        const Token& methodTok = peek();
        if (methodTok.type != TokenType::Identifier) {
            throw std::runtime_error("Expected crypto method at line " + std::to_string(methodTok.line));
        }
        std::string method = methodTok.value;
        advance();
        static const std::set<std::string> oneArg = {
            "sha256", "sha1", "hex_encode", "hex_decode",
            "base64_encode", "base64_decode", "random_bytes"
        };
        static const std::set<std::string> twoArg = {"hmac_sha256"};
        bool isXor = (method == "xor");
        if (!isXor && oneArg.find(method) == oneArg.end() && twoArg.find(method) == twoArg.end()) {
            throw std::runtime_error(nexaSuggestFromUse("Unknown crypto function 'crypto." + method +
                "' at line " + std::to_string(methodTok.line) +
                " (use xor, sha256, sha1, hmac_sha256, hex_encode, hex_decode, base64_encode, base64_decode, random_bytes)", method, "crypto."));
        }
        if (!match(TokenType::LParen)) {
            throw std::runtime_error("Expected '(' after crypto." + method + " at line " + std::to_string(peek().line));
        }
        AstNode node{AstNode::Type::CryptoCall, method, {}};
        node.children.push_back(parseValueExpr());
        if (isXor) {
            while (match(TokenType::Comma)) {
                node.children.push_back(parseValueExpr());
            }
            if (node.children.size() < 2) {
                throw std::runtime_error("crypto.xor(data, key...) requires at least one key at line " + std::to_string(line));
            }
        } else if (twoArg.find(method) != twoArg.end()) {
            if (!match(TokenType::Comma)) {
                throw std::runtime_error("Expected ',' in crypto." + method + "(a, b) at line " + std::to_string(peek().line));
            }
            node.children.push_back(parseValueExpr());
        }
        if (!match(TokenType::RParen)) {
            throw std::runtime_error("Expected ')' after crypto." + method + "(...) at line " + std::to_string(peek().line));
        }
        return node;
    }

    static int termArity(const std::string& m) {
        if (m == "spinner") return 1;   // tick; an optional label makes two
        if (m == "progress") return 2;  // done, total; an optional width makes three
        if (m == "color" || m == "bg" || m == "move") return 2;
        if (m == "bold" || m == "dim" || m == "italic" || m == "underline" || m == "reverse" ||
            m == "raw" || m == "cursor" || m == "alt_screen") return 1;
        if (m == "clear" || m == "clear_line" || m == "clear_eol" || m == "home" || m == "hide_cursor" || m == "show_cursor" ||
            m == "getkey" || m == "key_available" || m == "width" || m == "height") return 0;
        // Direct control: the termios flag words and control characters.
        if (m == "c_iflag" || m == "c_oflag" || m == "c_cflag" || m == "c_lflag" || m == "restore") return 0;
        if (m == "set_c_iflag" || m == "set_c_oflag" || m == "set_c_cflag" || m == "set_c_lflag" || m == "c_cc") return 1;
        if (m == "set_c_cc") return 2;
        return -1;
    }

    static int termArityMax(const std::string& m) {
        if (m == "spinner") return 2;
        if (m == "progress") return 3;
        return termArity(m);
    }

    AstNode parseTermCall() {
        size_t line = peek().line;
        if (!modules_.hasTerm()) {
            throw std::runtime_error("term.* requires #include <std/term> at line " + std::to_string(line));
        }
        if (!match(TokenType::Identifier) || tokens_[pos_ - 1].value != "term") {
            throw std::runtime_error("Expected 'term' at line " + std::to_string(line));
        }
        if (!match(TokenType::Dot)) {
            throw std::runtime_error("Expected '.' at line " + std::to_string(peek().line));
        }
        const Token& methodTok = peek();
        if (methodTok.type != TokenType::Identifier) {
            throw std::runtime_error("Expected term method at line " + std::to_string(methodTok.line));
        }
        const std::string m = methodTok.value;
        advance();  // method name
        // term.ICANON, term.VMIN, ...: a flag constant, written without parentheses.
        if (termFlagConst(m) && peek().type != TokenType::LParen) {
            AstNode k{AstNode::Type::TermCall, m, {}};
            k.line = line;
            return k;
        }
        const int arity = termArity(m);
        if (arity < 0) {
            if (!m.empty() && m[0] >= 'A' && m[0] <= 'Z') {
                NexaSuggest near(m, "term.");
                for (const TermFlagConst* c = termFlagConsts(); c->name; ++c) near.consider(c->name);
                throw std::runtime_error("Unknown term flag 'term." + m + "'" + near.text() + " at line " +
                                         std::to_string(methodTok.line) +
                                         " (flags are the termios names: IGNBRK, BRKINT, ICRNL, OPOST, CS8, ISIG, ICANON, ECHO, VMIN, ...)");
            }
            throw std::runtime_error(nexaSuggestFromUse("Unknown term method 'term." + m + "' at line " + std::to_string(methodTok.line) +
                " (use color, bg, bold, dim, italic, underline, reverse, clear, clear_line, move, home, "
                "hide_cursor, show_cursor, cursor, alt_screen, clear_eol, progress, spinner, raw, getkey, key_available, width, height, c_iflag, c_oflag, c_cflag, c_lflag, set_c_iflag, set_c_oflag, set_c_cflag, set_c_lflag, c_cc, set_c_cc, restore)", m, "term."));
        }
        if (!match(TokenType::LParen)) {
            throw std::runtime_error("Expected '(' after term." + m + " at line " + std::to_string(peek().line));
        }
        AstNode node{AstNode::Type::TermCall, m, {}};
        node.line = line;
        const int arityMax = termArityMax(m);
        for (int i = 0; i < arityMax; i++) {
            if (i >= arity && peek().type == TokenType::RParen) break;  // the optional ones are done
            if (i > 0 && !match(TokenType::Comma)) {
                throw std::runtime_error("Expected ',' in term." + m + "(...) at line " + std::to_string(peek().line));
            }
            node.children.push_back(parseValueExpr());
        }
        if (!match(TokenType::RParen)) {
            throw std::runtime_error("Expected ')' after term." + m + "(...) at line " + std::to_string(peek().line));
        }
        return node;
    }

    // Statement form: consumes the trailing ';'. The value methods are usable
    // as statements too (their result is simply dropped).
    AstNode parseTermStmt() {
        AstNode node = parseTermCall();
        if (!match(TokenType::Semicolon)) {
            throw std::runtime_error("Expected ';' after term." + node.value + "(...) at line " + std::to_string(peek().line));
        }
        return node;
    }

    AstNode parseResultMake() {
        const Token& nameTok = peek();
        size_t line = nameTok.line;
        if (nameTok.type != TokenType::Identifier || (nameTok.value != "ok" && nameTok.value != "err")) {
            throw std::runtime_error("Expected ok(...) or err(...) at line " + std::to_string(line));
        }
        std::string kind = nameTok.value;
        advance();
        if (!match(TokenType::LParen)) {
            throw std::runtime_error("Expected '(' after " + kind + " at line " + std::to_string(peek().line));
        }
        AstNode node{AstNode::Type::ResultMake, kind, {}};
        if (kind == "ok") {
            if (peek().type != TokenType::RParen) {
                node.children.push_back(parseValueExpr());
                if (peek().type == TokenType::Comma) {
                    throw std::runtime_error("ok(...) takes at most one value at line " + std::to_string(peek().line));
                }
            }
        } else {
            if (peek().type == TokenType::RParen) {
                throw std::runtime_error("err(...) requires an error message at line " + std::to_string(line));
            }
            node.children.push_back(parseValueExpr());
            if (peek().type == TokenType::Comma) {
                throw std::runtime_error("err(...) takes one argument at line " + std::to_string(peek().line));
            }
        }
        if (!match(TokenType::RParen)) {
            throw std::runtime_error("Expected ')' after " + kind + "(...) at line " + std::to_string(peek().line));
        }
        return node;
    }

    AstNode parseHttpCall() {
        size_t line = peek().line;
        if (!modules_.hasHttp()) {
            throw std::runtime_error("http.* requires #include <std/network> at line " + std::to_string(line));
        }
        if (!match(TokenType::Identifier) || tokens_[pos_ - 1].value != "http") {
            throw std::runtime_error("Expected 'http' at line " + std::to_string(line));
        }
        if (!match(TokenType::Dot)) {
            throw std::runtime_error("Expected '.' at line " + std::to_string(peek().line));
        }
        const Token& methodTok = peek();
        // `delete` is a keyword, but after `http.` there is nothing else it
        // could be, so http.delete(url) reads the way the verb does.
        std::string method;
        if (methodTok.type == TokenType::Identifier) method = methodTok.value;
        else if (methodTok.type == TokenType::Delete) method = "delete";
        else throw std::runtime_error("Expected http method at line " + std::to_string(methodTok.line));
        advance();
        // The required arguments, then whether one more is allowed after them:
        // the []string of raw header lines for the verbs that send headers,
        // the port for http.localhost.
        int fixed;
        bool optTail;
        std::string shape, tail;
        if (method == "get" || method == "delete") { fixed = 1; optTail = true; shape = "url"; tail = "[, headers]"; }
        else if (method == "post" || method == "put" || method == "patch") { fixed = 2; optTail = true; shape = "url, body"; tail = "[, headers]"; }
        else if (method == "request") { fixed = 3; optTail = true; shape = "method, url, body"; tail = "[, headers]"; }
        else if (method == "localhost") { fixed = 0; optTail = true; shape = ""; tail = "[port]"; }
        else if (method == "accept" || method == "close") { fixed = 1; optTail = false; shape = "server"; }
        else if (method == "reply") { fixed = 3; optTail = true; shape = "request, status, body"; tail = "[, headers]"; }
        else if (method == "raw") { fixed = 2; optTail = false; shape = "request, text"; }
        else {
            throw std::runtime_error(nexaSuggestFromUse("Unknown http function 'http." + method +
                "' at line " + std::to_string(methodTok.line) +
                " (use get, post, put, patch, delete, request, localhost, accept, reply, raw, close)", method, "http."));
        }
        if (!match(TokenType::LParen)) {
            throw std::runtime_error("Expected '(' after http." + method + " at line " + std::to_string(peek().line));
        }
        AstNode node{AstNode::Type::HttpCall, method, {}};
        for (int i = 0; i < fixed; i++) {
            if (i > 0 && !match(TokenType::Comma)) {
                throw std::runtime_error("Expected ',' in http." + method + "(" + shape + ") at line " +
                    std::to_string(peek().line));
            }
            node.children.push_back(parseValueExpr());
        }
        // With no required arguments the optional one stands alone, so there is
        // no comma in front of it: http.localhost() and http.localhost(8080).
        if (optTail) {
            bool present = fixed == 0 ? peek().type != TokenType::RParen
                                      : peek().type == TokenType::Comma;
            if (present) {
                if (fixed > 0) advance();
                node.children.push_back(parseValueExpr());
            }
        }
        if (!match(TokenType::RParen)) {
            throw std::runtime_error("Expected ')' after http." + method + "(" + shape + tail +
                ") at line " + std::to_string(peek().line));
        }
        return node;
    }

    AstNode parseTcpCall() {
        size_t line = peek().line;
        if (!modules_.hasTcp()) {
            throw std::runtime_error("tcp.* requires #include <std/network> at line " + std::to_string(line));
        }
        if (!match(TokenType::Identifier) || tokens_[pos_ - 1].value != "tcp") {
            throw std::runtime_error("Expected 'tcp' at line " + std::to_string(line));
        }
        if (!match(TokenType::Dot)) {
            throw std::runtime_error("Expected '.' at line " + std::to_string(peek().line));
        }
        const Token& methodTok = peek();
        if (methodTok.type != TokenType::Identifier) {
            throw std::runtime_error("Expected tcp method at line " + std::to_string(methodTok.line));
        }
        std::string method = methodTok.value;
        advance();
        // The required arguments, then whether one more is allowed after them:
        // the byte cap on tcp.recv, which defaults when it is left off.
        int fixed;
        bool optTail = false;
        std::string shape, tail;
        if (method == "connect") { fixed = 2; optTail = true; shape = "host, port"; tail = "[, ms]"; }
        else if (method == "listen") { fixed = 1; shape = "port"; }
        else if (method == "timeout") { fixed = 2; shape = "handle, ms"; }
        else if (method == "accept") { fixed = 1; shape = "listener"; }
        else if (method == "send") { fixed = 2; shape = "handle, data"; }
        else if (method == "recv") { fixed = 1; optTail = true; shape = "handle"; tail = "[, max]"; }
        else if (method == "port" || method == "close") { fixed = 1; shape = "handle"; }
        else {
            throw std::runtime_error(nexaSuggestFromUse("Unknown tcp function 'tcp." + method +
                "' at line " + std::to_string(methodTok.line) +
                " (use connect, listen, accept, send, recv, timeout, port, close)", method, "tcp."));
        }
        if (!match(TokenType::LParen)) {
            throw std::runtime_error("Expected '(' after tcp." + method + " at line " + std::to_string(peek().line));
        }
        AstNode node{AstNode::Type::TcpCall, method, {}};
        for (int i = 0; i < fixed; i++) {
            if (i > 0 && !match(TokenType::Comma)) {
                throw std::runtime_error("Expected ',' in tcp." + method + "(" + shape + ") at line " +
                    std::to_string(peek().line));
            }
            node.children.push_back(parseValueExpr());
        }
        if (optTail && peek().type == TokenType::Comma) {
            advance();
            node.children.push_back(parseValueExpr());
        }
        if (!match(TokenType::RParen)) {
            throw std::runtime_error("Expected ')' after tcp." + method + "(" + shape + tail +
                ") at line " + std::to_string(peek().line));
        }
        return node;
    }

    // upnp.forward(port[, protocol]), upnp.remove(port[, protocol]), upnp.external_ip()
    AstNode parseUpnpCall() {
        size_t line = peek().line;
        if (!modules_.hasTcp()) {
            throw std::runtime_error("upnp.* requires #include <std/network> at line " + std::to_string(line));
        }
        pos_ += 2;  // upnp .
        const Token& methodTok = peek();
        std::string method = methodTok.value;
        advance();
        size_t fixed = 0;
        bool optTail = false;
        std::string shape;
        if (method == "forward" || method == "remove") { fixed = 1; optTail = true; shape = "port[, protocol]"; }
        else if (method == "external_ip") { fixed = 0; }
        else {
            throw std::runtime_error(nexaSuggestFromUse("Unknown upnp function 'upnp." + method +
                "' at line " + std::to_string(methodTok.line) +
                " (use forward, remove, external_ip)", method, "upnp."));
        }
        if (!match(TokenType::LParen)) {
            throw std::runtime_error("Expected '(' after upnp." + method + " at line " + std::to_string(peek().line));
        }
        AstNode node{AstNode::Type::UpnpCall, method, {}};
        node.line = line;
        for (size_t i = 0; i < fixed; i++) {
            node.children.push_back(parseValueExpr());
        }
        if (optTail && peek().type == TokenType::Comma) {
            advance();
            node.children.push_back(parseValueExpr());
        }
        if (!match(TokenType::RParen)) {
            throw std::runtime_error("Expected ')' after upnp." + method + "(" + shape + ") at line " +
                std::to_string(peek().line));
        }
        return node;
    }

    AstNode parseUdpCall() {
        size_t line = peek().line;
        if (!modules_.hasUdp()) {
            throw std::runtime_error("udp.* requires #include <std/network> at line " + std::to_string(line));
        }
        if (!match(TokenType::Identifier) || tokens_[pos_ - 1].value != "udp") {
            throw std::runtime_error("Expected 'udp' at line " + std::to_string(line));
        }
        if (!match(TokenType::Dot)) {
            throw std::runtime_error("Expected '.' at line " + std::to_string(peek().line));
        }
        const Token& methodTok = peek();
        if (methodTok.type != TokenType::Identifier) {
            throw std::runtime_error("Expected udp method at line " + std::to_string(methodTok.line));
        }
        std::string method = methodTok.value;
        advance();
        // The required arguments, then whether one more is allowed after them:
        // the byte cap on udp.recv, which defaults when it is left off, exactly
        // as it does on tcp.recv.
        int fixed;
        bool optTail = false;
        std::string shape, tail;
        if (method == "open") { fixed = 1; shape = "port"; }
        else if (method == "send") { fixed = 4; shape = "handle, host, port, data"; }
        else if (method == "recv") { fixed = 1; optTail = true; shape = "handle"; tail = "[, max]"; }
        else if (method == "port" || method == "close" ||
                 method == "sender" || method == "sender_port") { fixed = 1; shape = "handle"; }
        else {
            throw std::runtime_error(nexaSuggestFromUse("Unknown udp function 'udp." + method +
                "' at line " + std::to_string(methodTok.line) +
                " (use open, port, send, recv, sender, sender_port, close)", method, "udp."));
        }
        if (!match(TokenType::LParen)) {
            throw std::runtime_error("Expected '(' after udp." + method + " at line " + std::to_string(peek().line));
        }
        AstNode node{AstNode::Type::UdpCall, method, {}};
        for (int i = 0; i < fixed; i++) {
            if (i > 0 && !match(TokenType::Comma)) {
                throw std::runtime_error("Expected ',' in udp." + method + "(" + shape + ") at line " +
                    std::to_string(peek().line));
            }
            node.children.push_back(parseValueExpr());
        }
        if (optTail && peek().type == TokenType::Comma) {
            advance();
            node.children.push_back(parseValueExpr());
        }
        if (!match(TokenType::RParen)) {
            throw std::runtime_error("Expected ')' after udp." + method + "(" + shape + tail +
                ") at line " + std::to_string(peek().line));
        }
        return node;
    }

    AstNode parseJsonCall() {
        size_t line = peek().line;
        if (!modules_.hasJson()) {
            throw std::runtime_error("json.* requires #include <std/json> at line " + std::to_string(line));
        }
        if (!match(TokenType::Identifier) || tokens_[pos_ - 1].value != "json") {
            throw std::runtime_error("Expected 'json' at line " + std::to_string(line));
        }
        if (!match(TokenType::Dot)) {
            throw std::runtime_error("Expected '.' at line " + std::to_string(peek().line));
        }
        const Token& methodTok = peek();
        if (methodTok.type != TokenType::Identifier) {
            throw std::runtime_error("Expected json method at line " + std::to_string(methodTok.line));
        }
        std::string method = methodTok.value;
        advance();
        if (method != "parse" && method != "stringify" && method != "of" && method != "null" &&
            method != "bool" && method != "int" && method != "float" && method != "string" &&
            method != "array" && method != "object") {
            throw std::runtime_error(nexaSuggestFromUse("Unknown json function 'json." + method +
                "' at line " + std::to_string(methodTok.line) +
                " (use parse, stringify, of, null, bool, int, float, string, array, object)", method, "json."));
        }
        if (!match(TokenType::LParen)) {
            throw std::runtime_error("Expected '(' after json." + method + " at line " + std::to_string(peek().line));
        }
        AstNode node{AstNode::Type::JsonCall, method, {}};
        if (method == "null" || method == "array" || method == "object") {
            if (!match(TokenType::RParen)) {
                throw std::runtime_error("Expected ')' after json." + method + "() at line " + std::to_string(peek().line));
            }
            return node;
        }
        node.children.push_back(parseValueExpr());
        if (method == "stringify" && match(TokenType::Comma)) {
            node.children.push_back(parseValueExpr());
        }
        if (!match(TokenType::RParen)) {
            throw std::runtime_error("Expected ')' after json." + method + "(...) at line " + std::to_string(peek().line));
        }
        return node;
    }

    AstNode parseDllCall() {
        size_t line = peek().line;
        if (!modules_.hasDll()) {
            throw std::runtime_error("dll.call requires #include <std/dll> at line " + std::to_string(line));
        }
        if (!match(TokenType::Identifier) || tokens_[pos_ - 1].value != "dll") {
            throw std::runtime_error("Expected 'dll' at line " + std::to_string(line));
        }
        if (!match(TokenType::Dot)) {
            throw std::runtime_error("Expected '.' at line " + std::to_string(peek().line));
        }
        const Token& methodTok = peek();
        if (methodTok.type != TokenType::Identifier || methodTok.value != "call") {
            throw std::runtime_error("Expected 'call' at line " + std::to_string(methodTok.line));
        }
        advance();
        if (!match(TokenType::LParen)) {
            throw std::runtime_error("Expected '(' at line " + std::to_string(peek().line));
        }
        const Token& handleTok = peek();
        if (handleTok.type != TokenType::Identifier) {
            throw std::runtime_error("Expected handle variable at line " + std::to_string(handleTok.line));
        }
        advance();
        std::string handleVar = handleTok.value;
        if (!match(TokenType::Comma)) {
            throw std::runtime_error("Expected ',' at line " + std::to_string(peek().line));
        }
        const Token& symTok = peek();
        if (symTok.type != TokenType::String) {
            throw std::runtime_error("Expected symbol name string at line " + std::to_string(symTok.line));
        }
        advance();
        AstNode result{AstNode::Type::DllCall, symTok.value, {}};
        result.children.push_back({AstNode::Type::ExprVarRef, handleVar, {}});
        while (match(TokenType::Comma)) {
            result.children.push_back(parseValueExpr());
        }
        if (!match(TokenType::RParen)) {
            throw std::runtime_error("Expected ')' at line " + std::to_string(peek().line));
        }
        if (!match(TokenType::Semicolon)) {
            throw std::runtime_error("Expected ';' at line " + std::to_string(peek().line));
        }
        return result;
    }

    AstNode parsePathVarFileCall() {
        size_t line = peek().line;
        if (!modules_.hasFile()) {
            throw std::runtime_error("pathVar.Write/Append requires #include <std/file> at line " + std::to_string(line));
        }
        const Token& nameTok = peek();
        if (nameTok.type != TokenType::Identifier) {
            throw std::runtime_error("Expected variable name at line " + std::to_string(line));
        }
        advance();
        std::string pathVar = nameTok.value;
        if (!match(TokenType::Dot)) {
            throw std::runtime_error("Expected '.' at line " + std::to_string(peek().line));
        }
        const Token& methodTok = peek();
        if (methodTok.type != TokenType::Identifier || (methodTok.value != "Write" && methodTok.value != "Append")) {
            throw std::runtime_error("Expected .Write or .Append at line " + std::to_string(peek().line));
        }
        bool isAppend = (methodTok.value == "Append");
        advance();
        if (!match(TokenType::LParen)) {
            throw std::runtime_error("Expected '(' at line " + std::to_string(peek().line));
        }
        AstNode pathArg{AstNode::Type::ExprVarRef, pathVar, {}};
        AstNode contentArg = parseValueExpr();
        AstNode node{isAppend ? AstNode::Type::FileAppend : AstNode::Type::FileWrite, "", {}};
        node.children.push_back(pathArg);
        node.children.push_back(contentArg);
        if (!match(TokenType::RParen)) {
            throw std::runtime_error("Expected ')' at line " + std::to_string(peek().line));
        }
        if (!match(TokenType::Semicolon)) {
            throw std::runtime_error("Expected ';' at line " + std::to_string(peek().line));
        }
        return node;
    }

    // Most gfx builtins hand something back, but the drawing ones are
    // `static void` in include/GfxRuntime.hpp. Used as a value they would
    // transpile to `int x = __nexa_gfx_rect(...)` and surface as a clang
    // error naming a generated variable, so they are named here and refused
    // in the parser instead. The split is the runtime signatures, not
    // Modules.txt: gfx.poll is void too, while gfx.text and gfx.poly are not.
    // Returns the "what it does" clause for a void method, or nullptr.
    static const char* gfxVoidCallHint(const std::string& m) {
        if (m == "clear") return "gfx.clear(r, g, b) paints the whole window";
        if (m == "plot") return "gfx.plot(x, y, r, g, b) draws to the window";
        if (m == "fill") return "gfx.fill(x, y, w, h, r, g, b) draws to the window";
        if (m == "rect") return "gfx.rect(x, y, w, h, r, g, b) draws to the window";
        if (m == "line") return "gfx.line(x1, y1, x2, y2, r, g, b[, t]) draws to the window";
        if (m == "circle") return "gfx.circle(cx, cy, rad, r, g, b) draws to the window";
        if (m == "fill_circle") return "gfx.fill_circle(cx, cy, rad, r, g, b) draws to the window";
        if (m == "ellipse") return "gfx.ellipse(cx, cy, rx, ry, r, g, b) draws to the window";
        if (m == "fill_ellipse") return "gfx.fill_ellipse(cx, cy, rx, ry, r, g, b) draws to the window";
        if (m == "arc") return "gfx.arc(cx, cy, rad, a0, a1, r, g, b) draws to the window";
        if (m == "pie") return "gfx.pie(cx, cy, rad, a0, a1, r, g, b) draws to the window";
        if (m == "round_rect") return "gfx.round_rect(x, y, w, h, rad, r, g, b) draws to the window";
        if (m == "fill_round_rect") return "gfx.fill_round_rect(x, y, w, h, rad, r, g, b) draws to the window";
        if (m == "tri") return "gfx.tri(x1, y1, x2, y2, x3, y3, r, g, b) draws to the window";
        if (m == "fill_tri") return "gfx.fill_tri(x1, y1, x2, y2, x3, y3, r, g, b) draws to the window";
        if (m == "present") return "gfx.present() shows what you drew";
        if (m == "poll") return "gfx.poll() takes in the window's input";
        if (m == "close") return "gfx.close() closes the window";
        if (m == "maxfps") return "gfx.maxfps(fps) sets the frame cap";
        return nullptr;
    }

    // std/ui: every method, its argument range, how to write it, and whether it
    // hands back a value. A drawing call has none, and is refused in value
    // position the way gfx's are.
    struct UiMethod { const char* name; int lo; int hi; const char* sig; bool value; };
    static const UiMethod* uiMethod(const std::string& m) {
        static const UiMethod table[] = {
            {"open", 3, 3, "ui.open(title, w, h)", true},
            {"background", 0, 0, "ui.background()", false},
            {"theme", 0, 1, "ui.theme(name) or ui.theme()", true},
            {"style", 0, 1, "ui.style(name) or ui.style()", true},
            {"accent", 3, 3, "ui.accent(r, g, b)", false},
            {"rounding", 1, 1, "ui.rounding(px)", false},
            {"font_size", 1, 1, "ui.font_size(px)", false},
            {"text", 3, 7, "ui.text(x, y, s[, size[, r, g, b]])", true},
            {"heading", 3, 4, "ui.heading(x, y, s[, size])", true},
            {"caption", 3, 3, "ui.caption(x, y, s)", true},
            {"text_width", 1, 2, "ui.text_width(s[, size])", true},
            {"text_height", 0, 1, "ui.text_height([size])", true},
            {"panel", 4, 5, "ui.panel(x, y, w, h[, title])", false},
            {"separator", 3, 3, "ui.separator(x, y, w)", false},
            {"button", 5, 6, "ui.button(x, y, w, h, label[, kind])", true},
            {"checkbox", 4, 4, "ui.checkbox(x, y, label, checked)", true},
            {"toggle", 4, 4, "ui.toggle(x, y, label, on)", true},
            {"radio", 5, 5, "ui.radio(x, y, label, current, value)", true},
            {"slider", 6, 6, "ui.slider(x, y, w, value, min, max)", true},
            {"progress", 4, 4, "ui.progress(x, y, w, fraction)", false},
            {"textbox", 4, 5, "ui.textbox(x, y, w, text[, placeholder])", true},
            {"dropdown", 5, 5, "ui.dropdown(x, y, w, items, selected)", true},
            {"tabs", 5, 5, "ui.tabs(x, y, w, labels, selected)", true},
            {"list", 6, 6, "ui.list(x, y, w, h, items, selected)", true},
            {"table", 7, 7, "ui.table(x, y, w, h, headers, rows, selected)", true},
            {"menubar", 3, 3, "ui.menubar(x, y, w)", false},
            {"menu", 4, 4, "ui.menu(x, y, label, items)", true},
            {"dialog", 3, 3, "ui.dialog(title, message, buttons)", true},
            {"tooltip", 1, 1, "ui.tooltip(text)", false},
        };
        for (const UiMethod& u : table) {
            if (m == u.name) return &u;
        }
        return nullptr;
    }

    AstNode parseUiCall(bool requireSemicolon, bool valuePosition = false) {
        size_t line = peek().line;
        if (!modules_.hasUi()) {
            throw std::runtime_error("ui.* requires #include <std/ui> at line " + std::to_string(line));
        }
        advance();  // ui
        if (!match(TokenType::Dot)) {
            throw std::runtime_error("Expected '.' at line " + std::to_string(peek().line));
        }
        const Token& methodTok = peek();
        if (methodTok.type != TokenType::Identifier) {
            throw std::runtime_error("Expected ui method at line " + std::to_string(methodTok.line));
        }
        std::string method = methodTok.value;
        advance();
        const UiMethod* spec = uiMethod(method);
        if (!spec) {
            throw std::runtime_error(nexaSuggestFromUse("Unknown ui method 'ui." + method + "' at line " + std::to_string(methodTok.line) +
                " (use open, background, theme, style, accent, rounding, font_size, text, heading, caption, text_width,"
                " text_height, panel, separator, button, checkbox, toggle, radio, slider, progress, textbox, dropdown, tabs, list, table,"
                " menubar, menu, dialog, tooltip)", method, "ui."));
        }
        if (!match(TokenType::LParen)) {
            throw std::runtime_error("Expected '(' after ui." + method + " at line " + std::to_string(peek().line));
        }
        AstNode node{AstNode::Type::UiCall, method, {}};
        if (peek().type != TokenType::RParen) {
            node.children.push_back(parseValueExpr());
            while (match(TokenType::Comma)) node.children.push_back(parseValueExpr());
        }
        if (!match(TokenType::RParen)) {
            throw std::runtime_error("Expected ')' after ui." + method + "(...) at line " + std::to_string(peek().line));
        }
        int got = (int)node.children.size();
        // ui.text takes a size, or a size and a colour: not half a colour.
        bool badShape = got < spec->lo || got > spec->hi || (method == "text" && (got == 5 || got == 6));
        if (badShape) {
            throw std::runtime_error(std::string(spec->sig) + " takes " +
                (spec->lo == spec->hi ? std::to_string(spec->lo) : std::to_string(spec->lo) + " to " + std::to_string(spec->hi)) +
                (spec->hi == 1 && spec->lo == 1 ? " argument" : " arguments") + ", not " + std::to_string(got) +
                " at line " + std::to_string(line));
        }
        // ui.theme(name) and ui.style(name) set and have nothing to give; with
        // no name they read.
        bool gives = spec->value && !((method == "theme" || method == "style") && got == 1);
        if (valuePosition && !gives) {
            throw std::runtime_error(std::string(spec->sig) + " draws or sets something and has no value" +
                "; you aren't allowed to turn it into a variable at line " + std::to_string(line));
        }
        if (requireSemicolon && !match(TokenType::Semicolon)) {
            throw std::runtime_error("Expected ';' at line " + std::to_string(peek().line));
        }
        return node;
    }

    AstNode parseGfxCall(bool requireSemicolon, bool valuePosition = false) {
        size_t line = peek().line;
        if (!modules_.hasGfx()) {
            throw std::runtime_error("gfx.* requires #include <std/gfx> at line " + std::to_string(line));
        }
        if (!match(TokenType::Identifier) || tokens_[pos_ - 1].value != "gfx") {
            throw std::runtime_error("Expected 'gfx' at line " + std::to_string(line));
        }
        if (!match(TokenType::Dot)) {
            throw std::runtime_error("Expected '.' at line " + std::to_string(peek().line));
        }
        const Token& methodTok = peek();
        if (methodTok.type != TokenType::Identifier) {
            throw std::runtime_error("Expected gfx method at line " + std::to_string(methodTok.line));
        }
        std::string method = methodTok.value;
        advance();
        int argc = -1;
        int argcMax = -1;
        if (method == "open") { argc = 3; argcMax = 4; }
        else if (method == "resize") { argc = 2; argcMax = 3; }
        else if (method == "close" || method == "poll" || method == "present" || method == "closed"
                 || method == "mouse_x" || method == "mouse_y" || method == "drop"
                 || method == "width" || method == "height" || method == "scale"
                 || method == "wheel" || method == "wheel_x" || method == "typed" || method == "pads"
                 || method == "audio_queued" || method == "audio_flush") argc = 0;
        else if (method == "pad" || method == "pad_pressed" || method == "pad_axis") argc = 2;
        // One strength shakes both motors, two drive them apart.
        else if (method == "rumble") { argc = 2; argcMax = 3; }
        else if (method == "fullscreen" || method == "borderless"
                 || method == "ontop" || method == "transparent" || method == "threads") { argc = 0; argcMax = 1; }
        else if (method == "key" || method == "pressed" || method == "released"
                 || method == "mouse" || method == "maxfps") argc = 1;
        else if (method == "get") argc = 2;
        else if (method == "clear") argc = 3;
        else if (method == "plot") argc = 5;
        else if (method == "fill") argc = 7;
        else if (method == "rect") argc = 7;
        else if (method == "line") { argc = 7; argcMax = 8; }
        else if (method == "circle" || method == "fill_circle") argc = 6;
        else if (method == "ellipse" || method == "fill_ellipse") argc = 7;
        else if (method == "arc" || method == "pie") argc = 8;
        else if (method == "round_rect" || method == "fill_round_rect") argc = 8;
        else if (method == "tri" || method == "fill_tri") argc = 9;
        else if (method == "poly" || method == "fill_poly") argc = 5;
        else if (method == "smooth") { argc = 5; argcMax = 6; }
        else if (method == "text") { argc = 6; argcMax = 7; }
        else if (method == "text_size") { argc = 0; argcMax = 1; }
        else if (method == "text_width" || method == "text_height") { argc = 1; argcMax = 2; }
        else if (method == "title") { argc = 0; argcMax = 1; }
        else if (method == "opendialog" || method == "openfile") { argc = 0; argcMax = 1; if (method == "openfile") method = "opendialog"; }
        else if (method == "image" || method == "decode" || method == "image_w" || method == "image_h"
                 || method == "sample" || method == "sound") argc = 1;
        else if (method == "audio") { argc = 0; argcMax = 1; }
        else if (method == "play" || method == "loop") { argc = 1; argcMax = 2; }
        else if (method == "stop" || method == "volume") { argc = 0; argcMax = 1; }
        else if (method == "blit") { argc = 3; argcMax = 9; }
        else if (method == "upload") { argc = 3; argcMax = 4; }
        else if (method == "blit_rot") { argc = 4; argcMax = 6; }
        else if (method == "icon") argc = 1;
        else if (method == "cursor") { argc = 0; argcMax = 1; }
        else if (method == "alpha") { argc = 0; argcMax = 1; }
        else if (method == "save") argc = 1;
        else {
            throw std::runtime_error(nexaSuggestFromUse("Unknown gfx method 'gfx." + method +
                "' at line " + std::to_string(methodTok.line) +
                " (use open, close, resize, width, height, scale, title, icon, cursor, poll, closed, clear, plot, fill, rect, round_rect, fill_round_rect, line, smooth, circle, fill_circle, ellipse, fill_ellipse, arc, pie, tri, fill_tri, poly, fill_poly, text, text_size, text_width, text_height, get, present, image, decode, image_w, image_h, upload, blit, blit_rot, alpha, save, key, pressed, released, wheel, wheel_x, typed, mouse_x, mouse_y, mouse, pads, pad, pad_pressed, pad_axis, rumble, audio, sample, audio_queued, audio_flush, sound, play, loop, stop, volume, fullscreen, borderless, ontop, transparent, threads, maxfps)", method, "gfx."));
        }
        if (!match(TokenType::LParen)) {
            throw std::runtime_error("Expected '(' after gfx." + method + " at line " + std::to_string(peek().line));
        }
        AstNode node{AstNode::Type::GfxCall, method, {}};
        if (peek().type != TokenType::RParen) {
            node.children.push_back(parseValueExpr());
            while (match(TokenType::Comma)) {
                node.children.push_back(parseValueExpr());
            }
        }
        if (!match(TokenType::RParen)) {
            throw std::runtime_error("Expected ')' after gfx." + method + "(...) at line " + std::to_string(peek().line));
        }
        int got = (int)node.children.size();
        // Spelling out the shape signatures beats "argument count": a wrong
        // count is nearly always a forgotten colour or a swapped radius.
        auto shapeSignature = [](const std::string& m) {
            if (m == "rect") return std::string("gfx.rect(x, y, w, h, r, g, b)");
            if (m == "circle") return std::string("gfx.circle(cx, cy, rad, r, g, b)");
            if (m == "fill_circle") return std::string("gfx.fill_circle(cx, cy, rad, r, g, b)");
            if (m == "ellipse") return std::string("gfx.ellipse(cx, cy, rx, ry, r, g, b)");
            if (m == "fill_ellipse") return std::string("gfx.fill_ellipse(cx, cy, rx, ry, r, g, b)");
            if (m == "arc") return std::string("gfx.arc(cx, cy, rad, a0, a1, r, g, b)");
            if (m == "pie") return std::string("gfx.pie(cx, cy, rad, a0, a1, r, g, b)");
            if (m == "round_rect") return std::string("gfx.round_rect(x, y, w, h, rad, r, g, b)");
            if (m == "fill_round_rect") return std::string("gfx.fill_round_rect(x, y, w, h, rad, r, g, b)");
            if (m == "icon") return std::string("gfx.icon(src)");
            if (m == "tri") return std::string("gfx.tri(x1, y1, x2, y2, x3, y3, r, g, b)");
            if (m == "fill_tri") return std::string("gfx.fill_tri(x1, y1, x2, y2, x3, y3, r, g, b)");
            if (m == "poly") return std::string("gfx.poly(xs, ys, r, g, b)");
            if (m == "fill_poly") return std::string("gfx.fill_poly(xs, ys, r, g, b)");
            if (m == "smooth") return std::string("gfx.smooth(xs, ys, r, g, b[, close])");
            return std::string();
        };
        if (argcMax >= 0) {
                if (method == "line") {
                    if (got < argc || got > argcMax) {
                        throw std::runtime_error("gfx.line(x1, y1, x2, y2, r, g, b[, t]) at line " + std::to_string(line));
                    }
                }
                if (method == "smooth" && (got < argc || got > argcMax)) {
                    throw std::runtime_error("gfx.smooth(xs, ys, r, g, b[, close]) at line " + std::to_string(line));
                }
            if (method == "blit" && got != 3 && got != 5 && got != 7 && got != 9) {
                throw std::runtime_error("gfx.blit(x, y, src[, w, h]) or gfx.blit(x, y, src, sx, sy, sw, sh[, dw, dh]) at line " + std::to_string(line));
            }
            // A rotated blit has no source-rect form, so 5 is a half-written
            // destination size rather than something to guess at.
            if (method == "blit_rot" && got != 4 && got != 6) {
                throw std::runtime_error("gfx.blit_rot(x, y, src, angle[, w, h]) at line " + std::to_string(line));
            }
            if (got < argc || got > argcMax) {
                if (method == "resize") {
                    throw std::runtime_error("gfx.resize(w, h[, scale]) at line " + std::to_string(line));
                }
                if (method == "text") {
                    throw std::runtime_error("gfx.text(x, y, s, r, g, b[, scale]) at line " + std::to_string(line));
                }
                if (method == "text_size") {
                    throw std::runtime_error("gfx.text_size() or gfx.text_size(n) at line " + std::to_string(line));
                }
                if (method == "text_width") {
                    throw std::runtime_error("gfx.text_width(s[, scale]) at line " + std::to_string(line));
                }
                if (method == "text_height") {
                    throw std::runtime_error("gfx.text_height(s[, scale]) at line " + std::to_string(line));
                }
                if (method == "title") {
                    throw std::runtime_error("gfx.title() or gfx.title(s) at line " + std::to_string(line));
                }
                if (method == "opendialog") {
                    throw std::runtime_error("gfx.opendialog([filter]) at line " + std::to_string(line));
                }
                if (method == "audio") {
                    throw std::runtime_error("gfx.audio([rate]) at line " + std::to_string(line));
                }
                if (method == "play" || method == "loop") {
                    throw std::runtime_error("gfx." + method + "(sound[, volume]) at line " + std::to_string(line));
                }
                if (method == "stop") {
                    throw std::runtime_error("gfx.stop() or gfx.stop(voice) at line " + std::to_string(line));
                }
                if (method == "volume") {
                    throw std::runtime_error("gfx.volume() or gfx.volume(v) at line " + std::to_string(line));
                }
                if (method == "alpha") {
                    throw std::runtime_error("gfx.alpha() or gfx.alpha(a) at line " + std::to_string(line));
                }
                if (method == "fullscreen") {
                    throw std::runtime_error("gfx.fullscreen() or gfx.fullscreen(on) at line " + std::to_string(line));
                }
                if (method == "borderless") {
                    throw std::runtime_error("gfx.borderless() or gfx.borderless(on) at line " + std::to_string(line));
                }
                if (method == "ontop") {
                    throw std::runtime_error("gfx.ontop() or gfx.ontop(on) at line " + std::to_string(line));
                }
                if (method == "threads") {
                    throw std::runtime_error("gfx.threads() or gfx.threads(on) at line " + std::to_string(line));
                }
                if (method == "transparent") {
                    throw std::runtime_error("gfx.transparent() or gfx.transparent(on) at line " + std::to_string(line));
                }
                if (method == "cursor") {
                    throw std::runtime_error("gfx.cursor() or gfx.cursor(on) at line " + std::to_string(line));
                }
                if (method == "rumble") {
                    throw std::runtime_error("gfx.rumble(index, strength) or gfx.rumble(index, low, high) at line " +
                        std::to_string(line));
                }
                throw std::runtime_error("gfx.open(title, w, h[, scale]) at line " + std::to_string(line));
            }
        } else if (got != argc) {
            if (method == "save") {
                throw std::runtime_error("gfx.save(path) at line " + std::to_string(line));
            }
            if (method == "sound") {
                throw std::runtime_error("gfx.sound(path) at line " + std::to_string(line));
            }
            std::string sig = shapeSignature(method);
            if (!sig.empty()) {
                throw std::runtime_error(sig + " at line " + std::to_string(line));
            }
            throw std::runtime_error("gfx." + method + " argument count at line " + std::to_string(line));
        }
        // Checked after the arity rules so a call that is wrong in both ways
        // still gets told its shape first.
        if (valuePosition) {
            if (const char* hint = gfxVoidCallHint(method)) {
                throw std::runtime_error(std::string(hint) +
                    "; you aren't allowed to turn it into a variable at line " + std::to_string(line));
            }
        }
        if (requireSemicolon && !match(TokenType::Semicolon)) {
            throw std::runtime_error("Expected ';' at line " + std::to_string(peek().line));
        }
        return node;
    }

    // gfx3d's drawing calls are `static void` in include/Gfx3dRuntime.hpp for
    // the same reason gfx's are, and are refused in value position for the
    // same reason: `let x = gfx3d.cube(...)` would otherwise reach clang as an
    // error about a generated variable. The split is the runtime signatures --
    // gfx3d.backend and gfx3d.renderer hand something back, the draws do not.
    static const char* gfx3dVoidCallHint(const std::string& m) {
        if (m == "clear") return "gfx3d.clear(r, g, b) paints the whole window";
        if (m == "tri") return "gfx3d.tri(x1, y1, z1, x2, y2, z2, x3, y3, z3, r, g, b) draws to the window";
        if (m == "cube") return "gfx3d.cube(x, y, z, size, r, g, b) draws to the window";
        if (m == "box") return "gfx3d.box(x, y, z, w, h, d, r, g, b) draws to the window";
        if (m == "sphere") return "gfx3d.sphere(x, y, z, radius, r, g, b) draws to the window";
        if (m == "capsule") return "gfx3d.capsule(x1, y1, z1, x2, y2, z2, radius, r, g, b) draws to the window";
        if (m == "cylinder") return "gfx3d.cylinder(x1, y1, z1, x2, y2, z2, radius, r, g, b) draws to the window";
        if (m == "cone") return "gfx3d.cone(x1, y1, z1, x2, y2, z2, radius, r, g, b) draws to the window";
        if (m == "line3") return "gfx3d.line3(x1, y1, z1, x2, y2, z2, r, g, b) draws to the window";
        if (m == "grid") return "gfx3d.grid(size, step, r, g, b) draws to the window";
        if (m == "translate") return "gfx3d.translate(x, y, z) moves what you draw next";
        if (m == "rotate") return "gfx3d.rotate(rx, ry, rz) turns what you draw next";
        if (m == "scale") return "gfx3d.scale(s) resizes what you draw next";
        if (m == "reset") return "gfx3d.reset() puts the transform back";
        if (m == "draw") return "gfx3d.draw(id, x, y, z, scale, r, g, b) draws to the window";
        if (m == "light") return "gfx3d.light(x, y, z[, r, g, b]) aims the light";
        if (m == "camera") return "gfx3d.camera(ex, ey, ez, tx, ty, tz) moves the camera";
        if (m == "perspective") return "gfx3d.perspective(fov, near, far) sets the lens";
        if (m == "present") return "gfx3d.present() shows what you drew";
        if (m == "poll") return "gfx3d.poll() takes in the window's input";
        if (m == "close") return "gfx3d.close() closes the window";
        if (m == "maxfps") return "gfx3d.maxfps(fps) sets the frame cap";
        if (m == "use") return "gfx3d.use(texture) picks what the next shapes wear";
        if (m == "cursor") return "gfx3d.cursor(on) shows or hides the cursor";
        if (m == "mouse_lock") return "gfx3d.mouse_lock(on) holds the cursor for mouse-look; read the motion with gfx3d.mouse_dx() and gfx3d.mouse_dy()";
        return nullptr;
    }

    AstNode parseGfx3dCall(bool requireSemicolon, bool valuePosition = false) {
        size_t line = peek().line;
        if (!modules_.hasGfx3d()) {
            throw std::runtime_error("gfx3d.* requires #include <std/gfx3d> at line " + std::to_string(line));
        }
        if (!match(TokenType::Identifier) || tokens_[pos_ - 1].value != "gfx3d") {
            throw std::runtime_error("Expected 'gfx3d' at line " + std::to_string(line));
        }
        if (!match(TokenType::Dot)) {
            throw std::runtime_error("Expected '.' at line " + std::to_string(peek().line));
        }
        const Token& methodTok = peek();
        if (methodTok.type != TokenType::Identifier) {
            throw std::runtime_error("Expected gfx3d method at line " + std::to_string(methodTok.line));
        }
        std::string method = methodTok.value;
        advance();
        int argc = -1;
        // argcMax > argc marks a call that takes an optional tail: the reads
        // that double as writes (gfx3d.ambient, gfx3d.volume), the ones with a
        // defaulted argument (gfx3d.play, gfx3d.loop, gfx3d.stop, gfx3d.audio)
        // and gfx3d.light, whose tail is all-or-nothing rather than a range and
        // is checked separately below.
        int argcMax = -1;
        if (method == "open") argc = 3;
        else if (method == "close" || method == "poll" || method == "present" || method == "closed"
                 || method == "width" || method == "height" || method == "backend"
                 || method == "reset"
                 || method == "mouse_x" || method == "mouse_y"
                 || method == "mouse_dx" || method == "mouse_dy"
                 || method == "wheel" || method == "wheel_x" || method == "typed"
                 || method == "pads") argc = 0;
        // Mouse-look: the cursor shown or hidden, held in the window or let go.
        else if (method == "cursor" || method == "mouse_lock") argc = 1;
        else if (method == "scale") argc = 1;
        else if (method == "ambient") { argc = 0; argcMax = 1; }
        else if (method == "vsync") { argc = 0; argcMax = 1; }
        else if (method == "light") { argc = 3; argcMax = 6; }
        else if (method == "fog") { argc = 0; argcMax = 5; }
        else if (method == "mirror") { argc = 0; argcMax = 8; }
        else if (method == "shadow") argc = 0;
        else if (method == "lamp") { argc = 0; argcMax = 7; }
        else if (method == "glint") { argc = 0; argcMax = 1; }
        else if (method == "bloom") { argc = 0; argcMax = 1; }
        else if (method == "rays") { argc = 0; argcMax = 1; }
        else if (method == "exposure") argc = 1;
        else if (method == "grade") { argc = 0; argcMax = 2; }
        else if (method == "vignette") { argc = 0; argcMax = 1; }
        else if (method == "relief") { argc = 1; argcMax = 2; }
        else if (method == "merge" || method == "merged") argc = 0;
        else if (method == "terrain") argc = 7;
        else if (method == "ground") argc = 2;
        else if (method == "threads") { argc = 0; argcMax = 1; }
        else if (method == "weather") { argc = 1; argcMax = 2; }
        else if (method == "wind") argc = 2;
        // Sound. The same names and the same arities as std/gfx, down to which
        // argument may be left off, because it is the same mixer underneath --
        // see soundStackCpp in GfxRuntime.hpp. A program that knows gfx.play
        // knows this one, and anything else would be a difference with no
        // reason behind it.
        // Models. gfx3d.draw mirrors gfx3d.cube with a handle in front of it:
        // where to put it, how big, what colour.
        else if (method == "model") argc = 1;
        else if (method == "save") argc = 1;
        // glTF: a model with its skeleton, its animations and its own texture.
        else if (method == "gltf" || method == "model_texture" || method == "clips") argc = 1;
        else if (method == "clip" || method == "clip_length") argc = 2;
        else if (method == "pose") { argc = 3; argcMax = 6; }
        else if (method == "model_tris") argc = 1;
        else if (method == "draw") argc = 8;
        // Textures. gfx3d.texture loads one and hands back its handle;
        // gfx3d.use is state, like gfx3d.light: every solid shape after it
        // wears that texture, until gfx3d.use(0).
        else if (method == "texture") argc = 1;
        else if (method == "use") { argc = 1; argcMax = 2; }
        // Custom shaders. gfx3d.shader takes the two GLSL files, use_shader is
        // state like gfx3d.use, shader_set writes one number, shader_error says
        // why the last gfx3d.shader answered 0.
        else if (method == "shader") argc = 2;
        else if (method == "use_shader") argc = 1;
        else if (method == "shader_set") argc = 3;
        else if (method == "shader_error") argc = 0;
        else if (method == "sound" || method == "sample") argc = 1;
        else if (method == "play" || method == "loop") { argc = 1; argcMax = 2; }
        else if (method == "stop" || method == "volume"
                 || method == "audio") { argc = 0; argcMax = 1; }
        else if (method == "audio_queued" || method == "audio_flush") argc = 0;
        else if (method == "translate" || method == "rotate") argc = 3;
        else if (method == "maxfps" || method == "renderer" || method == "antialias"
                 || method == "key" || method == "pressed" || method == "released"
                 || method == "mouse") argc = 1;
        // Gamepads. The same names and arities as std/gfx, because it is the
        // same reader underneath -- see gfxPadStackCpp in GfxRuntime.hpp.
        else if (method == "pad" || method == "pad_pressed"
                 || method == "pad_axis") argc = 2;
        // One strength shakes both motors, two drive them apart.
        else if (method == "rumble") { argc = 2; argcMax = 3; }
        else if (method == "clear") argc = 3;
        else if (method == "perspective") argc = 3;
        else if (method == "camera") argc = 6;
        else if (method == "cube" || method == "sphere") argc = 7;
        else if (method == "ellipsoid") argc = 11;
        else if (method == "box") argc = 9;
        else if (method == "line3") argc = 9;
        else if (method == "grid") argc = 5;
        else if (method == "capsule" || method == "cylinder" || method == "cone") argc = 10;
        else if (method == "tri") argc = 12;
        else {
            throw std::runtime_error(nexaSuggestFromUse("Unknown gfx3d method 'gfx3d." + method +
                "' at line " + std::to_string(methodTok.line) +
                " (use open, close, poll, closed, present, width, height, clear, camera,"
                " perspective, tri, cube, box, sphere, capsule, cylinder, cone,"
                " line3, grid, translate, rotate, scale, reset, light, ambient, fog, mirror, shadow, lamp, glint, bloom,"
                " rays, exposure, grade, vignette,"
                " maxfps, vsync, renderer, antialias, backend, key, pressed,"
                " released, typed, wheel, wheel_x, mouse, mouse_x, mouse_y,"
                " mouse_dx, mouse_dy, cursor, mouse_lock, save,"
                " gltf, model_texture, clips, clip, clip_length, pose,"
                " pads, pad, pad_pressed, pad_axis, rumble,"
                " model, draw, model_tris, texture, use, relief, merge, merged, threads,"
                " weather, wind, terrain, ground,"
                " shader, use_shader, shader_set, shader_error,"
                " sound, play, loop, stop, volume,"
                " audio, sample, audio_queued, audio_flush)", method, "gfx3d."));
        }
        if (!match(TokenType::LParen)) {
            throw std::runtime_error("Expected '(' after gfx3d." + method + " at line " + std::to_string(peek().line));
        }
        AstNode node{AstNode::Type::Gfx3dCall, method, {}};
        if (peek().type != TokenType::RParen) {
            node.children.push_back(parseValueExpr());
            while (match(TokenType::Comma)) {
                node.children.push_back(parseValueExpr());
            }
        }
        if (!match(TokenType::RParen)) {
            throw std::runtime_error("Expected ')' after gfx3d." + method + "(...) at line " + std::to_string(peek().line));
        }
        const int got = (int)node.children.size();
        bool arityOk;
        if (method == "light") {
            // A colour is three numbers or none of them; four or five is a
            // half-written one rather than a form to guess at.
            arityOk = (got == 3 || got == 6);
        } else if (method == "fog") {
            // On, with a colour and the two distances, or off. A shorter
            // list is a half-written fog rather than a form to guess at.
            arityOk = (got == 0 || got == 5);
        } else if (method == "mirror") {
            // The glass, or the call that keeps the picture. Anything in
            // between is a half-written mirror.
            arityOk = (got == 0 || got == 8);
        } else if (method == "shadow") {
            arityOk = (got == 0);
        } else if (method == "lamp") {
            // Where it sits, how far it reaches, and a colour or none of one.
            // Anything else is a half-written lamp.
            arityOk = (got == 0 || got == 4 || got == 7);
        } else if (method == "pose") {
            // One animation, or two and the blend between them: a second
            // without its time and weight is a half-written blend.
            arityOk = (got == 3 || got == 6);
        } else if (method == "grade") {
            // Both numbers or neither: one is a half-written grade.
            arityOk = (got == 0 || got == 2);
        } else if (argcMax >= 0) {
            arityOk = (got >= argc && got <= argcMax);
        } else {
            arityOk = (got == argc);
        }
        if (!arityOk) {
            // The shape, not the count: a wrong count here is nearly always a
            // dropped coordinate, and twelve numbers in a row is exactly where
            // that happens.
            std::string sig;
            if (method == "open") sig = "gfx3d.open(title, w, h)";
            else if (method == "clear") sig = "gfx3d.clear(r, g, b)";
            else if (method == "camera") sig = "gfx3d.camera(ex, ey, ez, tx, ty, tz)";
            else if (method == "perspective") sig = "gfx3d.perspective(fov, near, far)";
            else if (method == "cube") sig = "gfx3d.cube(x, y, z, size, r, g, b)";
            else if (method == "box") sig = "gfx3d.box(x, y, z, w, h, d, r, g, b)";
            else if (method == "sphere") sig = "gfx3d.sphere(x, y, z, radius, r, g, b)";
            else if (method == "ellipsoid") sig = "gfx3d.ellipsoid(x, y, z, nx, ny, nz, radius, squash, r, g, b)";
            else if (method == "capsule") sig = "gfx3d.capsule(x1, y1, z1, x2, y2, z2, radius, r, g, b)";
            else if (method == "cylinder") sig = "gfx3d.cylinder(x1, y1, z1, x2, y2, z2, radius, r, g, b)";
            else if (method == "cone") sig = "gfx3d.cone(x1, y1, z1, x2, y2, z2, radius, r, g, b)";
            else if (method == "line3") sig = "gfx3d.line3(x1, y1, z1, x2, y2, z2, r, g, b)";
            else if (method == "grid") sig = "gfx3d.grid(size, step, r, g, b)";
            else if (method == "translate") sig = "gfx3d.translate(x, y, z)";
            else if (method == "rotate") sig = "gfx3d.rotate(rx, ry, rz)";
            else if (method == "scale") sig = "gfx3d.scale(s)";
            else if (method == "ambient") sig = "gfx3d.ambient() or gfx3d.ambient(level)";
            else if (method == "light") sig = "gfx3d.light(x, y, z) or gfx3d.light(x, y, z, r, g, b)";
            else if (method == "fog") sig = "gfx3d.fog(r, g, b, start, end) or gfx3d.fog()";
            else if (method == "mirror") sig = "gfx3d.mirror(x, y, z, nx, ny, nz, w, h) or gfx3d.mirror()";
            else if (method == "shadow") sig = "gfx3d.shadow()";
            else if (method == "lamp") sig = "gfx3d.lamp(x, y, z, reach) or gfx3d.lamp(x, y, z, reach, r, g, b) or gfx3d.lamp()";
            else if (method == "glint") sig = "gfx3d.glint() or gfx3d.glint(level)";
            else if (method == "bloom") sig = "gfx3d.bloom() or gfx3d.bloom(level)";
            else if (method == "rays") sig = "gfx3d.rays() or gfx3d.rays(level)";
            else if (method == "exposure") sig = "gfx3d.exposure(level)";
            else if (method == "grade") sig = "gfx3d.grade(saturation, warmth) or gfx3d.grade()";
            else if (method == "vignette") sig = "gfx3d.vignette() or gfx3d.vignette(level)";
            else if (method == "relief") sig = "gfx3d.relief(height, depth) or gfx3d.relief(0)";
            else if (method == "merge") sig = "gfx3d.merge()";
            else if (method == "merged") sig = "gfx3d.merged()";
            else if (method == "terrain") sig = "gfx3d.terrain(height, x, y, z, w, d, rise)";
            else if (method == "ground") sig = "gfx3d.ground(x, z)";
            else if (method == "threads") sig = "gfx3d.threads() or gfx3d.threads(on)";
            else if (method == "weather") sig = "gfx3d.weather(kind) or gfx3d.weather(kind, amount)";
            else if (method == "wind") sig = "gfx3d.wind(x, z)";
            else if (method == "tri") sig = "gfx3d.tri(x1, y1, z1, x2, y2, z2, x3, y3, z3, r, g, b)";
            else if (method == "maxfps") sig = "gfx3d.maxfps(fps)";
            else if (method == "vsync") sig = "gfx3d.vsync() or gfx3d.vsync(on)";
            else if (method == "renderer") sig = "gfx3d.renderer(name)";
            else if (method == "antialias") sig = "gfx3d.antialias(on)";
            else if (method == "key") sig = "gfx3d.key(name)";
            else if (method == "pressed") sig = "gfx3d.pressed(name)";
            else if (method == "released") sig = "gfx3d.released(name)";
            else if (method == "mouse") sig = "gfx3d.mouse(button)";
            else if (method == "cursor") sig = "gfx3d.cursor(on)";
            else if (method == "mouse_lock") sig = "gfx3d.mouse_lock(on)";
            else if (method == "pad") sig = "gfx3d.pad(index, button)";
            else if (method == "pad_pressed") sig = "gfx3d.pad_pressed(index, button)";
            else if (method == "pad_axis") sig = "gfx3d.pad_axis(index, axis)";
            else if (method == "rumble") sig = "gfx3d.rumble(index, strength) or gfx3d.rumble(index, low, high)";
            else if (method == "model") sig = "gfx3d.model(path)";
            else if (method == "save") sig = "gfx3d.save(path)";
            else if (method == "gltf") sig = "gfx3d.gltf(path)";
            else if (method == "model_texture") sig = "gfx3d.model_texture(id)";
            else if (method == "clips") sig = "gfx3d.clips(id)";
            else if (method == "clip") sig = "gfx3d.clip(id, name)";
            else if (method == "clip_length") sig = "gfx3d.clip_length(id, clip)";
            else if (method == "pose") sig = "gfx3d.pose(id, clip, t) or gfx3d.pose(id, clip, t, clip2, t2, w)";
            else if (method == "model_tris") sig = "gfx3d.model_tris(id)";
            else if (method == "draw") sig = "gfx3d.draw(id, x, y, z, scale, r, g, b)";
            else if (method == "texture") sig = "gfx3d.texture(path)";
            else if (method == "use") sig = "gfx3d.use(texture) or gfx3d.use(texture, size)";
            else if (method == "shader") sig = "gfx3d.shader(vertex_path, fragment_path)";
            else if (method == "use_shader") sig = "gfx3d.use_shader(shader)";
            else if (method == "shader_set") sig = "gfx3d.shader_set(shader, name, value)";
            else if (method == "sound") sig = "gfx3d.sound(path)";
            else if (method == "play") sig = "gfx3d.play(snd) or gfx3d.play(snd, volume)";
            else if (method == "loop") sig = "gfx3d.loop(snd) or gfx3d.loop(snd, volume)";
            else if (method == "stop") sig = "gfx3d.stop() or gfx3d.stop(voice)";
            else if (method == "volume") sig = "gfx3d.volume() or gfx3d.volume(level)";
            else if (method == "audio") sig = "gfx3d.audio() or gfx3d.audio(rate)";
            else if (method == "sample") sig = "gfx3d.sample(value)";
            else sig = "gfx3d." + method + "()";
            throw std::runtime_error(sig + " at line " + std::to_string(line));
        }
        if (valuePosition) {
            if (const char* hint = gfx3dVoidCallHint(method)) {
                throw std::runtime_error(std::string(hint) +
                    "; you aren't allowed to turn it into a variable at line " + std::to_string(line));
            }
        }
        if (requireSemicolon && !match(TokenType::Semicolon)) {
            throw std::runtime_error("Expected ';' at line " + std::to_string(peek().line));
        }
        return node;
    }

    AstNode parseRandomCall() {
        size_t line = peek().line;
        if (!modules_.hasRandom()) {
            throw std::runtime_error("random.* requires #include <std/random> at line " + std::to_string(line));
        }
        if (!match(TokenType::Identifier) || tokens_[pos_ - 1].value != "random") {
            throw std::runtime_error("Expected 'random' at line " + std::to_string(line));
        }
        if (!match(TokenType::Dot)) {
            throw std::runtime_error("Expected '.' at line " + std::to_string(peek().line));
        }
        const Token& methodTok = peek();
        if (methodTok.type != TokenType::Identifier) {
            throw std::runtime_error("Expected random method (int, seed) at line " + std::to_string(methodTok.line));
        }
        std::string method = methodTok.value;
        if (isRandomValueMethod(method)) {
            throw std::runtime_error("random." + method + " gives a value: use it in an expression, as in let x = random." +
                                     method + "(...); at line " + std::to_string(methodTok.line));
        }
        if (method != "int" && method != "seed" && method != "shuffle") {
            throw std::runtime_error(nexaSuggestFromUse("Unknown random method 'random." + method + "' at line " +
                                     std::to_string(methodTok.line) +
                                     " (use int, float, bool, chance, choice, shuffle, seed)", method, "random."));
        }
        advance();
        if (!match(TokenType::LParen)) {
            throw std::runtime_error("Expected '(' at line " + std::to_string(peek().line));
        }
        AstNode arg1 = parseValueExpr();
        if (method == "shuffle" && !isRandomListOperand(arg1)) {
            throw std::runtime_error("random.shuffle(list) takes a list variable or field, and reorders it in place, "
                                     "at line " + std::to_string(line));
        }
        AstNode node{method == "int" ? AstNode::Type::RandomInt
                     : method == "seed" ? AstNode::Type::RandomSeed : AstNode::Type::RandomCall,
                     method == "shuffle" ? "shuffle" : "", {}};
        node.children.push_back(arg1);
        if (method == "int") {
            if (!match(TokenType::Comma)) {
                throw std::runtime_error("Expected ',' in random.int(min, max) at line " + std::to_string(peek().line));
            }
            node.children.push_back(parseValueExpr());
        }
        if (!match(TokenType::RParen)) {
            throw std::runtime_error("Expected ')' at line " + std::to_string(peek().line));
        }
        if (!match(TokenType::Semicolon)) {
            throw std::runtime_error("Expected ';' at line " + std::to_string(peek().line));
        }
        return node;
    }

    AstNode parseTimeCall() {
        size_t line = peek().line;
        if (!modules_.hasTime()) {
            throw std::runtime_error("time.* requires #include <std/time> at line " + std::to_string(line));
        }
        if (!match(TokenType::Identifier) || tokens_[pos_ - 1].value != "time") {
            throw std::runtime_error("Expected 'time' at line " + std::to_string(line));
        }
        if (!match(TokenType::Dot)) {
            throw std::runtime_error("Expected '.' at line " + std::to_string(peek().line));
        }
        const Token& methodTok = peek();
        if (methodTok.type == TokenType::Identifier && timeWallArity(methodTok.value) >= 0) {
            throw std::runtime_error("time." + methodTok.value + "(...) hands back the time; use it as a value, "
                                     "e.g. let t = time." + methodTok.value + "(...); at line " +
                                     std::to_string(methodTok.line));
        }
        if (methodTok.type != TokenType::Identifier || methodTok.value != "sleep") {
            throw std::runtime_error("Expected time.sleep at line " + std::to_string(peek().line));
        }
        advance();
        if (!match(TokenType::LParen)) {
            throw std::runtime_error("Expected '(' at line " + std::to_string(peek().line));
        }
        AstNode durationArg = parseValueExpr();
        if (!match(TokenType::RParen)) {
            throw std::runtime_error("Expected ')' at line " + std::to_string(peek().line));
        }
        if (!match(TokenType::Semicolon)) {
            throw std::runtime_error("Expected ';' at line " + std::to_string(peek().line));
        }
        AstNode node{AstNode::Type::TimeSleep, "", {}};
        node.children.push_back(durationArg);
        return node;
    }

    AstNode parseTimeSeconds() {
        if (!modules_.hasTime()) {
            throw std::runtime_error(
                "time.seconds requires #include <std/time> at line " + std::to_string(peek().line));
        }
        if (!match(TokenType::Identifier) || tokens_[pos_ - 1].value != "time") {
            throw std::runtime_error("Expected 'time' at line " + std::to_string(peek().line));
        }
        if (!match(TokenType::Dot)) {
            throw std::runtime_error("Expected '.' at line " + std::to_string(peek().line));
        }
        if (!match(TokenType::Identifier) || tokens_[pos_ - 1].value != "seconds") {
            throw std::runtime_error("Expected time.seconds at line " + std::to_string(peek().line));
        }
        if (!match(TokenType::LParen)) {
            throw std::runtime_error("Expected '(' at line " + std::to_string(peek().line));
        }
        if (peek().type == TokenType::RParen) {
            throw std::runtime_error("time.seconds(n) takes how many seconds: time.sleep(time.seconds(1)) at line " +
                                     std::to_string(peek().line));
        }
        AstNode arg = parseValueExpr();
        if (!match(TokenType::RParen)) {
            throw std::runtime_error("Expected ')' at line " + std::to_string(peek().line));
        }
        return {AstNode::Type::TimeSeconds, "", {arg}};
    }

    AstNode parseTimeMilliseconds() {
        if (!modules_.hasTime()) {
            throw std::runtime_error(
                "time.milliseconds requires #include <std/time> at line " + std::to_string(peek().line));
        }
        if (!match(TokenType::Identifier) || tokens_[pos_ - 1].value != "time") {
            throw std::runtime_error("Expected 'time' at line " + std::to_string(peek().line));
        }
        if (!match(TokenType::Dot)) {
            throw std::runtime_error("Expected '.' at line " + std::to_string(peek().line));
        }
        if (!match(TokenType::Identifier) || tokens_[pos_ - 1].value != "milliseconds") {
            throw std::runtime_error("Expected time.milliseconds at line " + std::to_string(peek().line));
        }
        if (!match(TokenType::LParen)) {
            throw std::runtime_error("Expected '(' at line " + std::to_string(peek().line));
        }
        if (peek().type == TokenType::RParen) {
            throw std::runtime_error("time.milliseconds(n) takes how many milliseconds: time.sleep(time.milliseconds(1)) at line " +
                                     std::to_string(peek().line));
        }
        AstNode arg = parseValueExpr();
        if (!match(TokenType::RParen)) {
            throw std::runtime_error("Expected ')' at line " + std::to_string(peek().line));
        }
        return {AstNode::Type::TimeMilliseconds, "", {arg}};
    }

    // The wall clock: time.unix / unix_ms, time.format / format_utc, and the
    // parts of a date. -1 for a name that is none of them; otherwise the most
    // arguments it takes (each may also be called with one fewer, or none).
    static int timeWallArity(const std::string& m) {
        if (m == "unix" || m == "unix_ms") return 0;
        if (m == "format" || m == "format_utc") return 2;
        if (m == "year" || m == "month" || m == "day" || m == "hour" || m == "minute" ||
            m == "second" || m == "weekday") return 1;
        return -1;
    }

    AstNode parseTimeWall(const std::string& method) {
        size_t line = peek().line;
        if (!modules_.hasTime()) {
            throw std::runtime_error("time." + method + " requires #include <std/time> at line " + std::to_string(line));
        }
        advance();  // time
        advance();  // .
        advance();  // the method
        if (!match(TokenType::LParen)) {
            throw std::runtime_error("Expected '(' after time." + method + " at line " + std::to_string(peek().line));
        }
        AstNode node{AstNode::Type::TimeCall, method, {}};
        if (peek().type != TokenType::RParen) {
            node.children.push_back(parseValueExpr());
            while (match(TokenType::Comma)) node.children.push_back(parseValueExpr());
        }
        if (!match(TokenType::RParen)) {
            throw std::runtime_error("Expected ')' after time." + method + "(...) at line " + std::to_string(peek().line));
        }
        const int most = timeWallArity(method);
        const int least = (method == "format" || method == "format_utc") ? 1 : 0;
        const int got = (int)node.children.size();
        if (got < least || got > most) {
            std::string sig;
            if (most == 0) sig = "time." + method + "()";
            else if (least == 1) sig = "time." + method + "(pattern) or time." + method + "(pattern, t)";
            else sig = "time." + method + "() or time." + method + "(t)";
            throw std::runtime_error(sig + " at line " + std::to_string(line));
        }
        node.line = line;
        return node;
    }

    AstNode parseTimeNowMs() {
        if (!modules_.hasTime()) {
            throw std::runtime_error(
                "time.now_ms requires #include <std/time> at line " + std::to_string(peek().line));
        }
        if (!match(TokenType::Identifier) || tokens_[pos_ - 1].value != "time") {
            throw std::runtime_error("Expected 'time' at line " + std::to_string(peek().line));
        }
        if (!match(TokenType::Dot)) {
            throw std::runtime_error("Expected '.' at line " + std::to_string(peek().line));
        }
        if (!match(TokenType::Identifier) || tokens_[pos_ - 1].value != "now_ms") {
            throw std::runtime_error("Expected time.now_ms at line " + std::to_string(peek().line));
        }
        if (!match(TokenType::LParen)) {
            throw std::runtime_error("Expected '(' at line " + std::to_string(peek().line));
        }
        if (!match(TokenType::RParen)) {
            throw std::runtime_error("Expected ')' at line " + std::to_string(peek().line));
        }
        return {AstNode::Type::TimeNowMs, "", {}};
    }

    // Parses fn_name, fn(args), or os.*(...) for thread.spawn / thread.run.
    AstNode parseThreadJob() {
        if (peek().type == TokenType::Identifier && peek().value == "os") {
            AstNode call = parseOsCall(false);
            return {AstNode::Type::ThreadSpawn, "", {call}};
        }
        if (peek().type == TokenType::Identifier && pos_ + 1 < tokens_.size() &&
            tokens_[pos_ + 1].type == TokenType::LParen) {
            AstNode call = parseFnCallExpr();
            if (call.children.empty()) {
                return {AstNode::Type::ThreadSpawn, call.value, {}};
            }
            return {AstNode::Type::ThreadSpawn, "", {call}};
        }
        const Token& fnTok = peek();
        if (fnTok.type != TokenType::Identifier) {
            throw std::runtime_error("Expected function or os.* call at line " + std::to_string(fnTok.line));
        }
        advance();
        return {AstNode::Type::ThreadSpawn, fnTok.value, {}};
    }

    AstNode parseThreadWorkerExpr() {
        size_t line = peek().line;
        if (!modules_.hasThread()) {
            throw std::runtime_error("thread.worker requires #include <std/thread> at line " + std::to_string(line));
        }
        if (!match(TokenType::Identifier) || tokens_[pos_ - 1].value != "thread") {
            throw std::runtime_error("Expected 'thread' at line " + std::to_string(line));
        }
        if (!match(TokenType::Dot)) {
            throw std::runtime_error("Expected '.' at line " + std::to_string(peek().line));
        }
        if (!match(TokenType::Identifier) || tokens_[pos_ - 1].value != "worker") {
            throw std::runtime_error("Expected thread.worker at line " + std::to_string(peek().line));
        }
        if (!match(TokenType::LParen) || !match(TokenType::RParen)) {
            throw std::runtime_error("Expected '()' after thread.worker at line " + std::to_string(peek().line));
        }
        return {AstNode::Type::ThreadWorker, "", {}};
    }

    AstNode parseThreadSpawnExpr() {
        size_t line = peek().line;
        if (!modules_.hasThread()) {
            throw std::runtime_error("thread.spawn requires #include <std/thread> at line " + std::to_string(line));
        }
        if (!match(TokenType::Identifier) || tokens_[pos_ - 1].value != "thread") {
            throw std::runtime_error("Expected 'thread' at line " + std::to_string(line));
        }
        if (!match(TokenType::Dot)) {
            throw std::runtime_error("Expected '.' at line " + std::to_string(peek().line));
        }
        if (!match(TokenType::Identifier) || tokens_[pos_ - 1].value != "spawn") {
            throw std::runtime_error("Expected thread.spawn at line " + std::to_string(peek().line));
        }
        if (!match(TokenType::LParen)) {
            throw std::runtime_error("Expected '(' at line " + std::to_string(peek().line));
        }
        AstNode job = parseThreadJob();
        if (peek().type == TokenType::Dot || peek().type == TokenType::Arrow) {
            throw std::runtime_error(
                "thread.spawn runs a function call, f(x), not a method call; call the method from a "
                "function and spawn that: fn run(a: *T) { a.work(); } ... thread.spawn(run(&a)) at line " +
                std::to_string(peek().line));
        }
        if (!match(TokenType::RParen)) {
            throw std::runtime_error("Expected ')' after thread.spawn(...) at line " + std::to_string(peek().line));
        }
        return job;
    }

    AstNode parseThreadCall() {
        size_t line = peek().line;
        if (!modules_.hasThread()) {
            throw std::runtime_error("thread.* requires #include <std/thread> at line " + std::to_string(line));
        }
        if (!match(TokenType::Identifier) || tokens_[pos_ - 1].value != "thread") {
            throw std::runtime_error("Expected 'thread' at line " + std::to_string(line));
        }
        if (!match(TokenType::Dot)) {
            throw std::runtime_error("Expected '.' at line " + std::to_string(peek().line));
        }
        const Token& methodTok = peek();
        if (methodTok.type != TokenType::Identifier) {
            throw std::runtime_error("Expected thread method at line " + std::to_string(methodTok.line));
        }
        std::string method = methodTok.value;
        advance();
        // thread.lock(m) / thread.unlock(m): one thread at a time between them.
        if (method == "lock" || method == "unlock") {
            if (!match(TokenType::LParen)) {
                throw std::runtime_error("Expected '(' after thread." + method + " at line " + std::to_string(peek().line));
            }
            if (peek().type == TokenType::RParen) {
                throw std::runtime_error("thread." + method + "(m) takes the mutex: let m = thread.mutex(); at line " +
                                         std::to_string(peek().line));
            }
            AstNode handleArg = parseValueExpr();
            if (!match(TokenType::RParen)) {
                throw std::runtime_error("thread." + method + "(m) takes one mutex at line " + std::to_string(peek().line));
            }
            if (!match(TokenType::Semicolon)) {
                throw std::runtime_error("Expected ';' after thread." + method + "(...) at line " + std::to_string(peek().line));
            }
            AstNode n{AstNode::Type::ThreadLock, method, {handleArg}};
            n.line = line;
            return n;
        }
        if (method == "mutex") {
            throw std::runtime_error("thread.mutex() makes a mutex and hands it back; keep it: let m = thread.mutex(); at line " +
                                     std::to_string(methodTok.line));
        }
        if (method == "run") {
            if (!match(TokenType::LParen)) {
                throw std::runtime_error("Expected '(' after thread.run at line " + std::to_string(peek().line));
            }
            AstNode handleArg = parseValueExpr();
            if (!match(TokenType::Comma)) {
                throw std::runtime_error("Expected ',' in thread.run(worker, job) at line " + std::to_string(peek().line));
            }
            AstNode job = parseThreadJob();
            if (!match(TokenType::RParen)) {
                throw std::runtime_error("Expected ')' after thread.run(...) at line " + std::to_string(peek().line));
            }
            if (!match(TokenType::Semicolon)) {
                throw std::runtime_error("Expected ';' after thread.run(...) at line " + std::to_string(peek().line));
            }
            return {AstNode::Type::ThreadRun, "", {handleArg, job}};
        }
        if (method == "worker_join") {
            if (!match(TokenType::LParen)) {
                throw std::runtime_error("Expected '(' after thread.worker_join at line " + std::to_string(peek().line));
            }
            AstNode handleArg = parseValueExpr();
            if (!match(TokenType::RParen)) {
                throw std::runtime_error("Expected ')' after thread.worker_join(...) at line " + std::to_string(peek().line));
            }
            if (!match(TokenType::Semicolon)) {
                throw std::runtime_error("Expected ';' after thread.worker_join(...) at line " + std::to_string(peek().line));
            }
            return {AstNode::Type::ThreadWorkerJoin, "", {handleArg}};
        }
        if (method == "spawn" || method == "worker") {
            // thread.spawn(work); on its own would start a thread nobody can join.
            throw std::runtime_error("thread." + method + "(...) hands back a handle to keep: let t = thread." +
                                     method + "(...); then thread." + (method == "spawn" ? "join" : "worker_join") +
                                     "(t); at line " + std::to_string(methodTok.line));
        }
        if (method != "join") {
            throw std::runtime_error("Expected thread.join, thread.run, thread.worker_join, thread.lock or thread.unlock at line " +
                                     std::to_string(methodTok.line));
        }
        if (!match(TokenType::LParen)) {
            throw std::runtime_error("Expected '(' at line " + std::to_string(peek().line));
        }
        AstNode handleArg = parseValueExpr();
        if (!match(TokenType::RParen)) {
            throw std::runtime_error("Expected ')' at line " + std::to_string(peek().line));
        }
        if (!match(TokenType::Semicolon)) {
            throw std::runtime_error("Expected ';' at line " + std::to_string(peek().line));
        }
        return {AstNode::Type::ThreadJoin, "", {handleArg}};
    }

    // let Point { x, y } = p; — Ident or file.Ident, then '{'.
    bool looksLikeDestructure() const {
        if (peek().type != TokenType::Identifier) return false;
        size_t p = pos_ + 1;
        if (p < tokens_.size() && tokens_[p].type == TokenType::Dot &&
            p + 1 < tokens_.size() && tokens_[p + 1].type == TokenType::Identifier) {
            p += 2;
        }
        return p < tokens_.size() && tokens_[p].type == TokenType::LBrace;
    }

    AstNode parseLetDestructure(size_t line) {
        const Token& nameTok = peek();
        if (nameTok.type != TokenType::Identifier) {
            throw std::runtime_error("Expected a struct name at line " + std::to_string(nameTok.line));
        }
        advance();
        std::string sname = nameTok.value;
        if (isFilePrefix(sname) && peek().type == TokenType::Dot) {
            advance();
            const Token& part = peek();
            if (part.type != TokenType::Identifier) {
                throw std::runtime_error("Expected a name after '" + sname + ".' at line " +
                    std::to_string(part.line));
            }
            advance();
            sname = sname + "." + part.value;
        }
        if (peek().type == TokenType::LBracket) {
            sname += parseTypeArgs();
        }
        if (!match(TokenType::LBrace)) {
            throw std::runtime_error("Expected '{' after the struct name at line " +
                std::to_string(peek().line));
        }
        AstNode node{AstNode::Type::LetDestructure, sname, {}};
        node.line = line;
        node.srcFile = currentFilePath_;
        std::set<std::string> seen;
        if (peek().type != TokenType::RBrace) {
            for (;;) {
                const Token& f = peek();
                if (f.type != TokenType::Identifier) {
                    throw std::runtime_error("Expected a field name at line " + std::to_string(f.line));
                }
                if (!seen.insert(f.value).second) {
                    throw std::runtime_error("Duplicate field '" + f.value + "' at line " +
                        std::to_string(f.line));
                }
                advance();
                node.paramNames.push_back(f.value);
                if (!match(TokenType::Comma) || peek().type == TokenType::RBrace) break;
            }
        }
        if (node.paramNames.empty()) {
            throw std::runtime_error("Expected a field name inside '{}' at line " + std::to_string(line));
        }
        if (!match(TokenType::RBrace)) {
            throw std::runtime_error("Expected '}' at line " + std::to_string(peek().line));
        }
        if (!match(TokenType::Assign)) {
            throw std::runtime_error("Expected '=' after the fields at line " + std::to_string(peek().line));
        }
        node.children.push_back(parseValueExpr());
        if (!match(TokenType::Semicolon)) {
            throw std::runtime_error("Expected ';' at line " + std::to_string(peek().line));
        }
        return node;
    }

    // let (a, b) = t; takes a tuple apart. _ skips a part. The node is a
    // LetDestructure of __tupN: paramNames are the fields, paramTypes the names given.
    AstNode parseLetTuple(size_t line) {
        advance();  // (
        AstNode node{AstNode::Type::LetDestructure, "", {}};
        node.line = line;
        node.srcFile = currentFilePath_;
        std::set<std::string> seen;
        size_t n = 0;
        for (;;) {
            const Token& t = peek();
            if (t.type != TokenType::Identifier) {
                throw std::runtime_error("Expected a name in let (...) at line " + std::to_string(t.line));
            }
            if (t.value != "_") {
                if (!seen.insert(t.value).second) {
                    throw std::runtime_error("'" + t.value + "' is named twice in let (...) at line " + std::to_string(t.line));
                }
                node.paramNames.push_back("_" + std::to_string(n));
                node.paramTypes.push_back(t.value);
            }
            advance();
            n++;
            if (!match(TokenType::Comma) || peek().type == TokenType::RParen) break;
        }
        if (!match(TokenType::RParen)) {
            throw std::runtime_error("Expected ')' after the names at line " + std::to_string(peek().line));
        }
        if (n < 2) {
            throw std::runtime_error("let (...) takes a tuple apart: it names two or more parts at line " + std::to_string(line));
        }
        if (node.paramNames.empty()) {
            throw std::runtime_error("let (...) names no part: every name is _ at line " + std::to_string(line));
        }
        node.value = tupleStructName(n);
        if (!match(TokenType::Assign)) {
            throw std::runtime_error("Expected '=' after let (...) at line " + std::to_string(peek().line));
        }
        node.children.push_back(parseValueExpr());
        if (!match(TokenType::Semicolon)) {
            throw std::runtime_error("Expected ';' at line " + std::to_string(peek().line));
        }
        return node;
    }

    AstNode parseVariable() {
        size_t line = peek().line;
        if (!match(TokenType::Let)) {
            throw std::runtime_error("Expected 'let' at line " + std::to_string(line));
        }
        bool isConstVar = match(TokenType::Const);
        if (!isConstVar && looksLikeDestructure()) {
            return parseLetDestructure(line);
        }
        if (!isConstVar && peek().type == TokenType::LParen) {
            return parseLetTuple(line);
        }
        const Token& nameTok = peek();
        if (nameTok.type != TokenType::Identifier) {
            throw std::runtime_error("Expected variable name at line " + std::to_string(nameTok.line));
        }
        advance();
        std::string name = nameTok.value;
        std::string declType = "";
        bool isFixedArray = false;
        std::string arraySize = "";
        if (match(TokenType::Colon)) {
            declType = parseTypeName();
            if (match(TokenType::LBracket)) {
                const Token& sizeTok = peek();
                if (sizeTok.type != TokenType::Number) {
                    throw std::runtime_error("Fixed array size must be a constant integer at line " + std::to_string(sizeTok.line));
                }
                arraySize = sizeTok.value;
                advance();
                if (!match(TokenType::RBracket)) {
                    throw std::runtime_error("Expected ']' after array size at line " + std::to_string(peek().line));
                }
                isFixedArray = true;
                if (declType == "string" || declType == "bool" || nexaIsFloatType(declType) ||
                    (declType.size() >= 5 && declType.compare(0, 5, "enum:") == 0) ||
                    (!declType.empty() && declType[0] == '*') ||
                    declType == "void") {
                    throw std::runtime_error("Fixed array only supports integer types, char, or structs at line " + std::to_string(peek().line));
                }
            }
        }
        if (!match(TokenType::Assign)) {
            if (isConstVar && !isFixedArray) {
                throw std::runtime_error("const variable must have an initializer at line " + std::to_string(peek().line));
            }
            if (!match(TokenType::Semicolon)) {
                throw std::runtime_error("Expected '=' or ';' at line " + std::to_string(peek().line));
            }
            AstNode node{AstNode::Type::Variable, name, {}};
            node.initUninitialized = true;
            node.declType = declType;
            node.initIsInt = nexaIsNumericIntType(declType);
            node.initIsBool = (declType == "bool");
            node.initIsFloat = nexaIsFloatType(declType);
            node.initIsChar = (declType == "char");
            node.isFixedArray = isFixedArray;
            node.arraySize = arraySize;
            if (declType.size() >= 7 && declType.compare(0, 7, "struct:") == 0) {
                node.initIsInt = false;
                node.initIsBool = false;
                node.initIsFloat = false;
                node.initIsChar = false;
            }
            if (declType.size() >= 5 && declType.compare(0, 5, "enum:") == 0) {
                node.initIsInt = false;
                node.initIsBool = false;
                node.initIsFloat = false;
                node.initIsChar = false;
            }
            if (nexaIsFnType(declType) || nexaIsResultType(declType) || declType == "json") {
                node.initIsInt = false;
                node.initIsBool = false;
                node.initIsFloat = false;
                node.initIsChar = false;
            }
            return node;
        }
        if (isFixedArray) {
            throw std::runtime_error("Fixed array cannot have an initializer; use let name: type[size]; at line " + std::to_string(peek().line));
        }
        const Token& initTok = peek();
        AstNode node{AstNode::Type::Variable, name, {}};
        if (initTok.type == TokenType::Identifier && initTok.value == "dll") {
            if (!modules_.hasDll()) {
                throw std::runtime_error("dll.load requires #include <std/dll> at line " + std::to_string(line));
            }
            advance();
            if (!match(TokenType::Dot)) {
                throw std::runtime_error("Expected '.' at line " + std::to_string(peek().line));
            }
            const Token& methodTok = peek();
            if (methodTok.type != TokenType::Identifier || methodTok.value != "load") {
                throw std::runtime_error("Expected 'load' at line " + std::to_string(methodTok.line));
            }
            advance();
            if (!match(TokenType::LParen)) {
                throw std::runtime_error("Expected '(' at line " + std::to_string(peek().line));
            }
            const Token& pathTok = peek();
            if (pathTok.type != TokenType::String) {
                throw std::runtime_error("Expected string path at line " + std::to_string(pathTok.line));
            }
            advance();
            node.initValue = pathTok.value;
            node.initFromDllLoad = true;
            if (!match(TokenType::RParen)) {
                throw std::runtime_error("Expected ')' at line " + std::to_string(peek().line));
            }
        } else {
            // Any expression (calls, unary ! / ~ / -, string/array/io/file/..., parens, etc.).
            // parseTernary() also covers comparisons, arithmetic, and `cond ? a : b`.
            node.children.push_back(parseTernary());
            AstNode& b = node.children.back();
            if (b.type == AstNode::Type::IoReadln) {
                node.initFromReadln = true;
                node.children.clear();
            } else if (b.type == AstNode::Type::ExprArrayLiteral) {
                node.initFromArray = true;
                node.initIsInt = false;
            } else if (b.type == AstNode::Type::ExprMapLiteral) {
                node.initIsInt = false;
            } else if (b.type == AstNode::Type::FileRead) {
                node.initFromFileRead = true;
                node.initIsInt = false;
            } else if (b.type == AstNode::Type::FileCall &&
                       (b.value == "cwd" || b.value == "abspath" || b.value == "join" ||
                        b.value == "dirname" || b.value == "basename" || b.value == "extension" ||
                        b.value == "stem")) {
                node.initIsInt = false;
            } else if (b.type == AstNode::Type::FileCall &&
                       (b.value == "list" || b.value == "lines" || b.value == "walk")) {
                node.initFromArray = true;
                node.initIsInt = false;
                node.declType = "[]string";
            } else if (b.type == AstNode::Type::OsInfo && b.value == "environ") {
                node.initFromArray = true;
                node.initIsInt = false;
                node.declType = "[]string";
            } else if (b.type == AstNode::Type::ExprBoolLiteral) {
                node.initIsBool = true;
            } else if (b.type == AstNode::Type::ExprFloatLiteral) {
                node.initIsFloat = true;
            } else if (b.type == AstNode::Type::TimeNowMs) {
                node.initIsFloat = true;
            } else if (b.type == AstNode::Type::MathCall) {
                node.initIsFloat = true;
            } else if (b.type == AstNode::Type::RandomCall && b.value == "float") {
                node.initIsFloat = true;
            } else if (b.type == AstNode::Type::GfxCall && b.value == "pad_axis") {
                node.initIsFloat = true;
            } else if (b.type == AstNode::Type::RandomCall && (b.value == "bool" || b.value == "chance")) {
                node.initIsBool = true;
            } else if (b.type == AstNode::Type::StrMethod && (b.value == "split" || b.value == "tokens")) {
                node.initFromArray = true;
                node.initIsInt = false;
                node.declType = "[]string";
            } else if (b.type == AstNode::Type::StrMethod &&
                       (b.value == "contains" || b.value == "starts_with" || b.value == "ends_with")) {
                node.initIsBool = true;
            } else if (b.type == AstNode::Type::ExprCharLiteral) {
                node.initIsChar = true;
            } else if (b.type == AstNode::Type::ExprLambda || b.type == AstNode::Type::ExprStructLit ||
                       b.type == AstNode::Type::ExprEnumLit) {
                node.initIsInt = false;
            } else if (b.type == AstNode::Type::JsonCall) {
                node.initIsInt = false;
            } else if (b.type == AstNode::Type::ResultMake || b.type == AstNode::Type::HttpCall) {
                node.initIsInt = false;
            } else if (b.type == AstNode::Type::ExprSlice) {
                node.initIsInt = false;
            } else {
                node.initIsInt = !exprProducesString(b);
            }
        }
        // `let n = p.x`: the parser does not track what type each field has, so
        // the semantic pass, which does, gives the variable its type.
        if (declType.empty() && !node.children.empty() && astHasMemberAccess(node.children.back()) &&
            node.children.back().type != AstNode::Type::ExprStructLit &&
            node.children.back().type != AstNode::Type::ExprLambda) {
            node.typeFromFields = true;
        }
        if (!declType.empty()) {
            node.declType = declType;
            node.initIsInt = nexaIsNumericIntType(declType);
            node.initIsBool = (declType == "bool");
            node.initIsFloat = nexaIsFloatType(declType);
            node.initIsChar = (declType == "char");
            if (declType.size() >= 7 && declType.compare(0, 7, "struct:") == 0) {
                node.initIsInt = false;
                node.initIsBool = false;
                node.initIsFloat = false;
                node.initIsChar = false;
            }
            if (declType.size() >= 5 && declType.compare(0, 5, "enum:") == 0) {
                node.initIsInt = false;
                node.initIsBool = false;
                node.initIsFloat = false;
                node.initIsChar = false;
            }
            if (nexaIsFnType(declType) || nexaIsSliceType(declType) || nexaIsMapType(declType) ||
                nexaIsResultType(declType) || declType == "json") {
                node.initIsInt = false;
                node.initIsBool = false;
                node.initIsFloat = false;
                node.initIsChar = false;
            }
        }
        if (!match(TokenType::Semicolon)) {
            throw std::runtime_error("Expected ';' at line " + std::to_string(peek().line));
        }
        node.isConst = isConstVar;
        return node;
    }
};

}  // namespace nexa
