#pragma once

#include <string>
#include <vector>
#include <cctype>
#include <cstdio>
#include <limits>
#include <stdexcept>

namespace nexa {

// Token types for Nexa source
enum class TokenType {
    Include,
    String,
    Number,
    Float,
    Char,
    Identifier,
    Let,
    Const,
    If,
    Else,
    While,
    For,
    Return,
    Break,
    Continue,
    Defer,
    Goto,
    Try,
    Catch,
    Throw,
    Switch,
    Match,
    Struct,
    Enum,
    Case,
    Default,
    True,
    False,
    Fn,
    Extern,
    New,
    Delete,
    Sizeof,
    Main,
    LParen,
    RParen,
    LBrace,
    RBrace,
    LBracket,
    RBracket,
    Semicolon,
    Dot,
    Arrow,
    FatArrow,
    Ellipsis,
    DotDot,
    Comma,
    Colon,
    ColonColon,
    Assign,
    PlusAssign,
    MinusAssign,
    StarAssign,
    SlashAssign,
    PercentAssign,
    BitAndAssign,
    BitOrAssign,
    BitXorAssign,
    ShlAssign,
    ShrAssign,
    Equals,
    NotEquals,
    And,
    Or,
    Not,
    Less,
    LessEq,
    Greater,
    GreaterEq,
    Plus,
    Minus,
    PlusPlus,
    MinusMinus,
    Star,
    Slash,
    Percent,
    Shl,
    Shr,
    BitAnd,
    BitOr,
    BitXor,
    BitNot,
    Question,
    InlineCpp,
    InlineCppBlock,
    InlineAsmBlock,  // inline_asm!(operands) { text }: value is operands, \x1f, text
    Define,          // #define NAME body: value is what follows "define", continuations joined
    Undef,           // #undef NAME: value is what follows "undef"
    Directive,       // #if, #ifdef, #ifndef, #elif, #else, #endif, #error, #warning: value is "word rest"
    Hash,            // # in a macro body (stringize)
    HashHash,        // ## in a macro body (paste)
    Eof
};

struct Token {
    TokenType type;
    std::string value;
    size_t line;
    bool spaced = false;  // whitespace came before it: what #x keeps of the argument's spelling
};

class Lexer {
public:
    // filePath is only used to prefix diagnostics; passing it is optional so that
    // ad-hoc lexing (tests, tooling) still works without a file on disk.
    explicit Lexer(const std::string& source, const std::string& filePath = "", size_t firstLine = 1)
        : source_(source), filePath_(filePath), pos_(0), line_(firstLine) {}

    // Whether a token ends an expression, so a '-' after it is the binary operator.
    // Macro expansion asks it too: a body of -1 put after x is x - 1.
    static bool endsExpressionToken(TokenType t) {
        switch (t) {
            case TokenType::Identifier:
            case TokenType::Number:
            case TokenType::Float:
            case TokenType::String:
            case TokenType::Char:
            case TokenType::True:
            case TokenType::False:
            case TokenType::RParen:
            case TokenType::RBracket:
            case TokenType::PlusPlus:
            case TokenType::MinusMinus:
                return true;
            default:
                return false;
        }
    }

    // A #define body: '#' and '##' are tokens there, not directives.
    void setMacroBody(bool on) { macroBody_ = on; }

    std::vector<Token> tokenize() {
        std::vector<Token> tokens;
        size_t marked = 0;  // tokens before this have their spaced flag
        bool gap = false;   // whitespace or a comment since the last token
        while (pos_ < source_.size()) {
            if (tokens.size() > marked) {
                tokens[marked].spaced = gap;
                marked = tokens.size();
                gap = false;
            }
            const size_t before = pos_;
            skipWhitespace();
            if (pos_ != before) gap = true;
            if (pos_ >= source_.size()) break;

            char c = source_[pos_];
            // '-' only starts a negative literal in prefix position. After a token that can
            // end an expression it is the binary operator, so `x-1` is x - 1, not x (-1).
            const bool minusIsSign = !endsExpression(tokens);

            if (c == '/' && pos_ + 1 < source_.size() && source_[pos_ + 1] == '/') {
                gap = true;
                while (pos_ < source_.size() && source_[pos_] != '\n') pos_++;
            } else if (c == '/' && pos_ + 1 < source_.size() && source_[pos_ + 1] == '*') {
                gap = true;
                // An unterminated /* used to swallow the rest of the file silently, so a
                // stray comment opener could delete arbitrary code with no diagnostic.
                size_t commentLine = line_;
                pos_ += 2;
                bool closed = false;
                while (pos_ + 1 < source_.size()) {
                    if (source_[pos_] == '*' && source_[pos_ + 1] == '/') {
                        pos_ += 2;
                        closed = true;
                        break;
                    }
                    if (source_[pos_] == '\n') line_++;
                    pos_++;
                }
                if (!closed) fail("Unterminated block comment (opened with '/*')", commentLine);
            } else if (c == '#' && macroBody_) {
                const bool two = pos_ + 1 < source_.size() && source_[pos_ + 1] == '#';
                tokens.push_back({two ? TokenType::HashHash : TokenType::Hash, two ? "##" : "#", line_});
                pos_ += two ? 2 : 1;
            } else if (c == '#') {
                tokens.push_back(scanDirective());
            } else if (c == 'R' && pos_ + 1 < source_.size() && source_[pos_ + 1] == '"') {
                tokens.push_back(scanRawString());
            } else if (c == 'f' && pos_ + 1 < source_.size() && source_[pos_ + 1] == '"') {
                scanFString(tokens);
            } else if (c == '"') {
                tokens.push_back(scanString());
            } else if (c == '\'') {
                tokens.push_back(scanChar());
            } else if (isDigit(c) || (minusIsSign && c == '-' && pos_ + 1 < source_.size() && isDigit(source_[pos_ + 1]))) {
                tokens.push_back(scanNumber());
            } else if (isAlpha(c) || c == '_') {
                Token id = scanIdentifier();
                // After a dot, and / or / not are names: o.or(0) is a method, not ||.
                if ((id.type == TokenType::And || id.type == TokenType::Or || id.type == TokenType::Not) &&
                    !tokens.empty() && tokens.back().type == TokenType::Dot) {
                    id.type = TokenType::Identifier;
                }
                if (id.type == TokenType::Identifier && id.value == "inline_asm" && nextNonSpaceIs('!')) {
                    tokens.push_back(scanInlineAsm(id.line));
                    continue;
                }
                if (id.type == TokenType::InlineCpp) {
                    size_t lineStart = id.line;
                    skipWhitespace();
                    if (pos_ >= source_.size() || source_[pos_] != '!') {
                        fail("Expected '!' after inline_cpp", lineStart);
                    }
                    pos_++;
                    skipWhitespace();
                    if (pos_ >= source_.size() || source_[pos_] != '{') {
                        fail("Expected '{' after inline_cpp!", lineStart);
                    }
                    pos_++;
                    std::string body = scanInlineCppBody(lineStart);
                    tokens.push_back({TokenType::InlineCppBlock, body, lineStart});
                } else {
                    tokens.push_back(id);
                }
            } else if (c == '(') {
                tokens.push_back({TokenType::LParen, "(", line_});
                pos_++;
            } else if (c == ')') {
                tokens.push_back({TokenType::RParen, ")", line_});
                pos_++;
            } else if (c == '{') {
                tokens.push_back({TokenType::LBrace, "{", line_});
                pos_++;
            } else if (c == '}') {
                tokens.push_back({TokenType::RBrace, "}", line_});
                pos_++;
            } else if (c == '[') {
                tokens.push_back({TokenType::LBracket, "[", line_});
                pos_++;
            } else if (c == ']') {
                tokens.push_back({TokenType::RBracket, "]", line_});
                pos_++;
            } else if (c == ';') {
                tokens.push_back({TokenType::Semicolon, ";", line_});
                pos_++;
            } else if (c == '.' && pos_ + 2 < source_.size() && source_[pos_ + 1] == '.' && source_[pos_ + 2] == '.') {
                tokens.push_back({TokenType::Ellipsis, "...", line_});
                pos_ += 3;
            } else if (c == '.' && pos_ + 1 < source_.size() && source_[pos_ + 1] == '.') {
                tokens.push_back({TokenType::DotDot, "..", line_});
                pos_ += 2;
            } else if (c == '.' && pos_ + 1 < source_.size() && isDigit(source_[pos_ + 1]) && !tokens.empty() &&
                       (tokens.back().type == TokenType::Identifier || tokens.back().type == TokenType::RParen ||
                        tokens.back().type == TokenType::RBracket)) {
                // t.0 after a value is a tuple's first part: its field _0. t.0.1 takes the
                // second part of that.
                tokens.push_back({TokenType::Dot, ".", line_});
                pos_++;
                std::string field = "_";
                while (pos_ < source_.size() && isDigit(source_[pos_])) field += source_[pos_++];
                tokens.push_back({TokenType::Identifier, field, line_});
            } else if (c == '.' && pos_ + 1 < source_.size() && isDigit(source_[pos_ + 1])) {
                tokens.push_back(scanFloatFromDot());
            } else if (c == '.') {
                tokens.push_back({TokenType::Dot, ".", line_});
                pos_++;
            } else if (c == ',') {
                tokens.push_back({TokenType::Comma, ",", line_});
                pos_++;
            } else if (c == '?') {
                tokens.push_back({TokenType::Question, "?", line_});
                pos_++;
            } else if (c == ':' && pos_ + 1 < source_.size() && source_[pos_ + 1] == ':') {
                tokens.push_back({TokenType::ColonColon, "::", line_});
                pos_ += 2;
            } else if (c == ':') {
                tokens.push_back({TokenType::Colon, ":", line_});
                pos_++;
            } else if (c == '=' && pos_ + 1 < source_.size() && source_[pos_ + 1] == '=') {
                tokens.push_back({TokenType::Equals, "==", line_});
                pos_ += 2;
            } else if (c == '=' && pos_ + 1 < source_.size() && source_[pos_ + 1] == '>') {
                tokens.push_back({TokenType::FatArrow, "=>", line_});
                pos_ += 2;
            } else if (c == '=') {
                tokens.push_back({TokenType::Assign, "=", line_});
                pos_++;
            } else if (c == '!' && pos_ + 1 < source_.size() && source_[pos_ + 1] == '=') {
                tokens.push_back({TokenType::NotEquals, "!=", line_});
                pos_ += 2;
            } else if (c == '!') {
                tokens.push_back({TokenType::Not, "!", line_});
                pos_++;
            } else if (c == '&' && pos_ + 1 < source_.size() && source_[pos_ + 1] == '&') {
                tokens.push_back({TokenType::And, "&&", line_});
                pos_ += 2;
            } else if (c == '&' && pos_ + 1 < source_.size() && source_[pos_ + 1] == '=') {
                tokens.push_back({TokenType::BitAndAssign, "&=", line_});
                pos_ += 2;
            } else if (c == '&') {
                tokens.push_back({TokenType::BitAnd, "&", line_});
                pos_++;
            } else if (c == '|' && pos_ + 1 < source_.size() && source_[pos_ + 1] == '|') {
                tokens.push_back({TokenType::Or, "||", line_});
                pos_ += 2;
            } else if (c == '|' && pos_ + 1 < source_.size() && source_[pos_ + 1] == '=') {
                tokens.push_back({TokenType::BitOrAssign, "|=", line_});
                pos_ += 2;
            } else if (c == '|') {
                tokens.push_back({TokenType::BitOr, "|", line_});
                pos_++;
            } else if (c == '^' && pos_ + 1 < source_.size() && source_[pos_ + 1] == '=') {
                tokens.push_back({TokenType::BitXorAssign, "^=", line_});
                pos_ += 2;
            } else if (c == '^') {
                tokens.push_back({TokenType::BitXor, "^", line_});
                pos_++;
            } else if (c == '~') {
                tokens.push_back({TokenType::BitNot, "~", line_});
                pos_++;
            } else if (c == '<' && pos_ + 2 < source_.size() && source_[pos_ + 1] == '<' && source_[pos_ + 2] == '=') {
                tokens.push_back({TokenType::ShlAssign, "<<=", line_});
                pos_ += 3;
            } else if (c == '<' && pos_ + 1 < source_.size() && source_[pos_ + 1] == '<') {
                tokens.push_back({TokenType::Shl, "<<", line_});
                pos_ += 2;
            } else if (c == '<' && pos_ + 1 < source_.size() && source_[pos_ + 1] == '=') {
                tokens.push_back({TokenType::LessEq, "<=", line_});
                pos_ += 2;
            } else if (c == '<') {
                tokens.push_back({TokenType::Less, "<", line_});
                pos_++;
            } else if (c == '>' && pos_ + 2 < source_.size() && source_[pos_ + 1] == '>' && source_[pos_ + 2] == '=') {
                tokens.push_back({TokenType::ShrAssign, ">>=", line_});
                pos_ += 3;
            } else if (c == '>' && pos_ + 1 < source_.size() && source_[pos_ + 1] == '>') {
                tokens.push_back({TokenType::Shr, ">>", line_});
                pos_ += 2;
            } else if (c == '>' && pos_ + 1 < source_.size() && source_[pos_ + 1] == '=') {
                tokens.push_back({TokenType::GreaterEq, ">=", line_});
                pos_ += 2;
            } else if (c == '>') {
                tokens.push_back({TokenType::Greater, ">", line_});
                pos_++;
            } else if (c == '+' && pos_ + 1 < source_.size() && source_[pos_ + 1] == '+') {
                tokens.push_back({TokenType::PlusPlus, "++", line_});
                pos_ += 2;
            } else if (c == '+' && pos_ + 1 < source_.size() && source_[pos_ + 1] == '=') {
                tokens.push_back({TokenType::PlusAssign, "+=", line_});
                pos_ += 2;
            } else if (c == '+') {
                tokens.push_back({TokenType::Plus, "+", line_});
                pos_++;
            } else if (c == '-' && pos_ + 1 < source_.size() && source_[pos_ + 1] == '>') {
                tokens.push_back({TokenType::Arrow, "->", line_});
                pos_ += 2;
            } else if (c == '-' && pos_ + 1 < source_.size() && source_[pos_ + 1] == '-') {
                tokens.push_back({TokenType::MinusMinus, "--", line_});
                pos_ += 2;
            } else if (c == '-' && pos_ + 1 < source_.size() && source_[pos_ + 1] == '=') {
                tokens.push_back({TokenType::MinusAssign, "-=", line_});
                pos_ += 2;
            } else if (c == '-') {
                tokens.push_back({TokenType::Minus, "-", line_});
                pos_++;
            } else if (c == '*' && pos_ + 1 < source_.size() && source_[pos_ + 1] == '=') {
                tokens.push_back({TokenType::StarAssign, "*=", line_});
                pos_ += 2;
            } else if (c == '*') {
                tokens.push_back({TokenType::Star, "*", line_});
                pos_++;
            } else if (c == '/' && pos_ + 1 < source_.size() && source_[pos_ + 1] == '=') {
                tokens.push_back({TokenType::SlashAssign, "/=", line_});
                pos_ += 2;
            } else if (c == '/') {
                tokens.push_back({TokenType::Slash, "/", line_});
                pos_++;
            } else if (c == '%' && pos_ + 1 < source_.size() && source_[pos_ + 1] == '=') {
                tokens.push_back({TokenType::PercentAssign, "%=", line_});
                pos_ += 2;
            } else if (c == '%') {
                tokens.push_back({TokenType::Percent, "%", line_});
                pos_++;
            } else {
                pos_++;  // Skip unknown chars
            }
        }
        if (tokens.size() > marked) tokens[marked].spaced = gap;
        tokens.push_back({TokenType::Eof, "", line_});
        return tokens;
    }

private:
    std::string source_;
    std::string filePath_;
    size_t pos_;
    size_t line_;
    bool macroBody_ = false;

    // Every lexer diagnostic goes through here so they all carry the same
    // "<file>: <what> at line N" shape that the parser's errors already use.
    [[noreturn]] void fail(const std::string& what, size_t line) const {
        std::string msg;
        if (!filePath_.empty()) msg += filePath_ + ": ";
        msg += what + " at line " + std::to_string(line);
        throw std::runtime_error(msg);
    }

    // Renders a byte the way it appeared in source, so the diagnostic for an
    // unknown escape can quote it without emitting a raw control character.
    static std::string describeEscape(char c) {
        unsigned char u = static_cast<unsigned char>(c);
        if (u >= 32 && u < 127) return std::string("\\") + c;
        char buf[16];
        snprintf(buf, sizeof(buf), "\\x%02X", u);
        return buf;
    }

    static int hexValue(char c) {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        return -1;
    }

    // \xHH is documented as exactly two hex digits (SYNTAX/Core.txt). Anything
    // shorter used to silently produce a different byte, or none at all.
    char scanHexEscape(size_t startLine, const char* inWhat) {
        int value = 0;
        for (int i = 0; i < 2; i++) {
            int d = (pos_ < source_.size()) ? hexValue(source_[pos_]) : -1;
            if (d < 0) {
                fail(std::string("Escape '\\x' in ") + inWhat +
                     " needs exactly two hex digits (e.g. \\x41)", startLine);
            }
            value = value * 16 + d;
            pos_++;
        }
        return static_cast<char>(value);
    }

    // Shared by string and character literals so both accept the same set.
    // Returns false when `c` is not a recognized escape letter.
    bool decodeSimpleEscape(char c, char& out) const {
        switch (c) {
            case 'n':  out = '\n'; return true;
            case 't':  out = '\t'; return true;
            case 'r':  out = '\r'; return true;
            case 'a':  out = '\a'; return true;
            case 'b':  out = '\b'; return true;
            case 'f':  out = '\f'; return true;
            case 'v':  out = '\v'; return true;
            case '0':  out = '\0'; return true;
            case '\\': out = '\\'; return true;
            case '"':  out = '"';  return true;
            case '\'': out = '\''; return true;
            default:   return false;
        }
    }

    // <cctype> is undefined for negative values, and `char` is signed on x86, so every
    // byte >= 0x80 (UTF-8 source, \xHH bytes) would be UB. Classify through unsigned char.
    static bool isDigit(char c) { return std::isdigit(static_cast<unsigned char>(c)) != 0; }
    static bool isAlpha(char c) { return std::isalpha(static_cast<unsigned char>(c)) != 0; }
    static bool isAlnum(char c) { return std::isalnum(static_cast<unsigned char>(c)) != 0; }

    // True when the last token can terminate an expression, which makes a following
    // '-' the binary subtraction operator rather than the sign of a numeric literal.
    static bool endsExpression(const std::vector<Token>& tokens) {
        return !tokens.empty() && endsExpressionToken(tokens.back().type);
    }

    void skipWhitespace() {
        while (pos_ < source_.size()) {
            char c = source_[pos_];
            if (c == ' ' || c == '\t') {
                pos_++;
            } else if (c == '\n') {
                pos_++;
                line_++;
            } else if (c == '\r') {
                pos_++;
            } else {
                break;
            }
        }
    }

    // '#' starts a directive: #include (below), #define, #undef and the conditional and
    // diagnostic ones (#if ... #endif, #error, #warning, #line, #pragma), which Macros.hpp acts on. A
    // directive is one line; a backslash at its end continues it, as in C. A '#' alone on
    // a line is C's null directive, and does nothing.
    Token scanDirective() {
        size_t p = pos_ + 1;
        while (p < source_.size() && (source_[p] == ' ' || source_[p] == '\t')) p++;
        const size_t w = p;
        while (p < source_.size() && (isAlpha(source_[p]) || source_[p] == '_')) p++;
        const std::string word = source_.substr(w, p - w);
        const bool other = word == "if" || word == "ifdef" || word == "ifndef" || word == "elif" ||
                           word == "elifdef" || word == "elifndef" || word == "else" || word == "endif" ||
                           word == "error" || word == "warning" || word == "line" || word == "pragma";
        bool null = word.empty();
        for (size_t q = p; null && q < source_.size() && source_[q] != '\n'; q++) {
            if (source_[q] != ' ' && source_[q] != '\t' && source_[q] != '\r') null = false;
        }
        if (word == "define" || word == "undef" || other || null) {
            const size_t startLine = line_;
            std::string text;
            pos_ = p;
            while (pos_ < source_.size() && source_[pos_] != '\n') {
                if (source_[pos_] == '\\') {
                    size_t q = pos_ + 1;
                    while (q < source_.size() && (source_[q] == ' ' || source_[q] == '\t' || source_[q] == '\r')) q++;
                    if (q < source_.size() && source_[q] == '\n') {
                        text += ' ';
                        pos_ = q + 1;
                        line_++;
                        continue;
                    }
                }
                if (source_[pos_] != '\r') text += source_[pos_];
                pos_++;
            }
            if (word == "define") return {TokenType::Define, text, startLine};
            if (word == "undef") return {TokenType::Undef, text, startLine};
            return {TokenType::Directive, word + " " + text, startLine};
        }
        return scanInclude();
    }

    Token scanInclude() {
        size_t start = pos_;
        size_t startLine = line_;
        pos_++;  // skip #

        // #include <std/io>
        while (pos_ < source_.size() && source_[pos_] != '\n') {
            pos_++;
        }
        std::string value = source_.substr(start, pos_ - start);
        return {TokenType::Include, value, startLine};
    }

    Token scanString() {
        size_t startLine = line_;
        pos_++;  // skip opening "
        std::string value;
        while (pos_ < source_.size() && source_[pos_] != '"') {
            // A raw newline never continues a string: a missing closing quote used to
            // swallow following lines and surface as a bogus parse error far away.
            // Multi-line text is spelled R"(...)" instead.
            if (source_[pos_] == '\n') {
                fail("Unterminated string literal", startLine);
            }
            if (source_[pos_] == '\\') {
                pos_++;
                if (pos_ >= source_.size()) fail("Unterminated string literal", startLine);
                char c = source_[pos_++];
                char decoded;
                if (decodeSimpleEscape(c, decoded)) {
                    value += decoded;
                } else if (c == 'x' || c == 'X') {
                    value += scanHexEscape(startLine, "string literal");
                } else {
                    // Previously the backslash was dropped and the letter kept, so
                    // "\q" compiled to "q" with no diagnostic at all.
                    fail("Unknown escape sequence '" + describeEscape(c) + "' in string literal",
                         startLine);
                }
            } else {
                value += source_[pos_++];
            }
        }
        if (pos_ >= source_.size()) fail("Unterminated string literal", startLine);
        pos_++;  // skip closing "
        return {TokenType::String, value, startLine};
    }

    // f"total {n} items, {price:.2} each" -- text with values in it, split here into
    // the + chain it means: ("total " + (n) + " items, " + (price).__fmt(".2") + " each").
    // A bare {value} is exactly `"..." + value`, so it converts the way + already does;
    // a {value:spec} is formatted by the spec, which the transpiler checks against the
    // value's type. {{ and }} are literal braces. The value is lexed as ordinary Nexa,
    // so it may hold calls, indexing, strings and a ternary: a ':' outside brackets that
    // does not close a ?: is where the spec starts.
    void scanFString(std::vector<Token>& tokens) {
        const size_t startLine = line_;
        pos_ += 2;  // skip f"
        std::vector<Token> out;
        std::string text;
        bool anyValue = false;
        out.push_back({TokenType::LParen, "(", startLine});
        auto flushText = [&](bool always) {
            if (text.empty() && !always) return;
            if (out.size() > 1) out.push_back({TokenType::Plus, "+", startLine});
            out.push_back({TokenType::String, text, startLine});
            text.clear();
        };
        const char* unterminatedValue = "Unterminated {value} in f-string (missing '}')";
        while (pos_ < source_.size() && source_[pos_] != '"') {
            const char c = source_[pos_];
            if (c == '\n') fail("Unterminated string literal", startLine);
            if (c == '\\') {
                pos_++;
                if (pos_ >= source_.size()) fail("Unterminated string literal", startLine);
                char e = source_[pos_++];
                char decoded;
                if (decodeSimpleEscape(e, decoded)) {
                    text += decoded;
                } else if (e == 'x' || e == 'X') {
                    text += scanHexEscape(startLine, "string literal");
                } else {
                    fail("Unknown escape sequence '" + describeEscape(e) + "' in string literal", startLine);
                }
                continue;
            }
            if (c == '}') {
                if (pos_ + 1 < source_.size() && source_[pos_ + 1] == '}') {
                    text += '}';
                    pos_ += 2;
                    continue;
                }
                fail("Single '}' in f-string -- write }} for a literal brace", startLine);
            }
            if (c != '{') {
                text += c;
                pos_++;
                continue;
            }
            if (pos_ + 1 < source_.size() && source_[pos_ + 1] == '{') {
                text += '{';
                pos_ += 2;
                continue;
            }
            // {value} or {value:spec}
            pos_++;
            const size_t exprStart = pos_;
            int depth = 0;
            int ternaries = 0;
            while (pos_ < source_.size()) {
                const char v = source_[pos_];
                if (v == '\n') fail(unterminatedValue, startLine);
                if (v == '"' || v == '\'') {
                    // a string or char inside the value: its braces and quotes are its own
                    pos_++;
                    while (pos_ < source_.size() && source_[pos_] != v) {
                        if (source_[pos_] == '\n') fail(unterminatedValue, startLine);
                        if (source_[pos_] == '\\') pos_++;
                        pos_++;
                    }
                    if (pos_ >= source_.size()) fail(unterminatedValue, startLine);
                    pos_++;
                    continue;
                }
                if (v == '(' || v == '[' || v == '{') {
                    depth++;
                } else if (v == ')' || v == ']') {
                    if (depth > 0) depth--;
                } else if (v == '}') {
                    if (depth == 0) break;
                    depth--;
                } else if (depth == 0 && v == '?') {
                    ternaries++;
                } else if (depth == 0 && v == ':') {
                    if (pos_ + 1 < source_.size() && source_[pos_ + 1] == ':') {
                        pos_ += 2;
                        continue;
                    }
                    if (ternaries == 0) break;
                    ternaries--;
                }
                pos_++;
            }
            if (pos_ >= source_.size()) fail(unterminatedValue, startLine);
            const std::string expr = source_.substr(exprStart, pos_ - exprStart);
            std::string spec;
            const bool hasSpec = source_[pos_] == ':';
            if (hasSpec) {
                pos_++;
                while (pos_ < source_.size() && source_[pos_] != '}') {
                    if (source_[pos_] == '\n' || source_[pos_] == '"') fail(unterminatedValue, startLine);
                    spec += source_[pos_++];
                }
                if (pos_ >= source_.size()) fail(unterminatedValue, startLine);
            }
            pos_++;  // skip }
            if (expr.find_first_not_of(" \t\r") == std::string::npos) {
                fail("Empty {} in f-string -- put a value in it, or write {{ for a literal brace", startLine);
            }
            Lexer sub(expr, filePath_);
            sub.line_ = startLine;
            std::vector<Token> valueTokens = sub.tokenize();
            while (!valueTokens.empty() && valueTokens.back().type == TokenType::Eof) valueTokens.pop_back();
            // The leading text always goes out, even empty, so the chain starts with a
            // string and f"{a}{b}" joins two numbers rather than adding them.
            flushText(!anyValue);
            anyValue = true;
            out.push_back({TokenType::Plus, "+", startLine});
            out.push_back({TokenType::LParen, "(", startLine});
            for (Token& t : valueTokens) {
                t.line = startLine;
                out.push_back(std::move(t));
            }
            out.push_back({TokenType::RParen, ")", startLine});
            if (hasSpec) {
                out.push_back({TokenType::Dot, ".", startLine});
                out.push_back({TokenType::Identifier, "__fmt", startLine});
                out.push_back({TokenType::LParen, "(", startLine});
                out.push_back({TokenType::String, spec, startLine});
                out.push_back({TokenType::RParen, ")", startLine});
            }
        }
        if (pos_ >= source_.size()) fail("Unterminated string literal", startLine);
        pos_++;  // skip closing "
        if (!anyValue) {
            tokens.push_back({TokenType::String, text, startLine});
            return;
        }
        flushText(false);
        out.push_back({TokenType::RParen, ")", startLine});
        for (Token& t : out) tokens.push_back(std::move(t));
    }

    Token scanRawString() {
        size_t startLine = line_;
        pos_ += 2;  // skip R"
        std::string delimiter;
        while (pos_ < source_.size()) {
            char c = source_[pos_];
            if (c == '(') { pos_++; break; }
            if (c == ')' || c == '\\' || c == '"' || c == '\n') break;
            delimiter += c;
            pos_++;
        }
        if (pos_ >= source_.size() || source_[pos_ - 1] != '(') {
            fail("Malformed raw string literal (expected R\"(...)\" or R\"delim(...)delim\")",
                 startLine);
        }
        std::string value;
        std::string closing = ")" + delimiter + "\"";
        size_t closeLen = closing.size();
        while (pos_ + closeLen <= source_.size()) {
            if (source_.substr(pos_, closeLen) == closing) {
                pos_ += closeLen;
                return {TokenType::String, value, startLine};
            }
            if (source_[pos_] == '\n') line_++;
            value += source_[pos_++];
        }
        fail("Unterminated raw string literal (expected closing " + closing + ")", startLine);
    }

    Token scanIdentifier() {
        size_t start = pos_;
        size_t startLine = line_;
        while (pos_ < source_.size() && (isAlnum(source_[pos_]) || source_[pos_] == '_')) {
            pos_++;
        }
        std::string value = source_.substr(start, pos_ - start);

        TokenType type = TokenType::Identifier;
        if (value == "fn") type = TokenType::Fn;
        else if (value == "main") type = TokenType::Main;
        else if (value == "let") type = TokenType::Let;
        else if (value == "const") type = TokenType::Const;
        else if (value == "if") type = TokenType::If;
        else if (value == "else") type = TokenType::Else;
        else if (value == "while") type = TokenType::While;
        else if (value == "for") type = TokenType::For;
        else if (value == "return") type = TokenType::Return;
        else if (value == "break") type = TokenType::Break;
        else if (value == "continue") type = TokenType::Continue;
        else if (value == "defer") type = TokenType::Defer;
        else if (value == "goto") type = TokenType::Goto;
        else if (value == "try") type = TokenType::Try;
        else if (value == "catch") type = TokenType::Catch;
        else if (value == "throw") type = TokenType::Throw;
        else if (value == "switch") type = TokenType::Switch;
        else if (value == "match") type = TokenType::Match;
        else if (value == "struct") type = TokenType::Struct;
        else if (value == "enum") type = TokenType::Enum;
        else if (value == "case") type = TokenType::Case;
        else if (value == "default") type = TokenType::Default;
        else if (value == "true") type = TokenType::True;
        else if (value == "false") type = TokenType::False;
        else if (value == "extern") type = TokenType::Extern;
        else if (value == "new") type = TokenType::New;
        else if (value == "delete") type = TokenType::Delete;
        else if (value == "sizeof") type = TokenType::Sizeof;
        else if (value == "inline_cpp") type = TokenType::InlineCpp;
        // Word spellings of the logical operators (SYNTAX/ControlFlow.txt).
        else if (value == "and") type = TokenType::And;
        else if (value == "or") type = TokenType::Or;
        else if (value == "not") type = TokenType::Not;

        return {type, value, startLine};
    }

    bool nextNonSpaceIs(char want) const {
        size_t p = pos_;
        while (p < source_.size() && (source_[p] == ' ' || source_[p] == '\t')) p++;
        return p < source_.size() && source_[p] == want;
    }

    // inline_asm! [ ( operands ) ] { text }. The operands are kept as written, for the
    // parser to read; the text is raw, brace-matched like inline_cpp!'s.
    Token scanInlineAsm(size_t lineStart) {
        skipWhitespace();
        pos_++;  // the '!'
        skipWhitespace();
        std::string ops;
        if (pos_ < source_.size() && source_[pos_] == '(') {
            pos_++;
            int depth = 1;
            while (pos_ < source_.size()) {
                const char c = source_[pos_++];
                if (c == '(') depth++;
                if (c == ')' && --depth == 0) break;
                if (c == '\n') line_++;
                ops += c;
            }
            if (depth != 0) fail("Unclosed inline_asm!( ... ) operand list", lineStart);
            skipWhitespace();
        }
        if (pos_ >= source_.size() || source_[pos_] != '{') {
            fail("Expected '{' after inline_asm!", lineStart);
        }
        pos_++;
        std::string body = scanInlineCppBody(lineStart, "inline_asm!");
        return {TokenType::InlineAsmBlock, ops + "\x1f" + body, lineStart};
    }

    // Body inside inline_cpp! { ... }; brace depth only (strings/comments with } may need workarounds).
    std::string scanInlineCppBody(size_t startLine, const char* what = "inline_cpp!") {
        int depth = 1;
        std::string out;
        while (pos_ < source_.size() && depth > 0) {
            char c = source_[pos_];
            if (c == '{') {
                depth++;
                out += c;
                pos_++;
            } else if (c == '}') {
                depth--;
                if (depth == 0) {
                    pos_++;
                    break;
                }
                out += c;
                pos_++;
            } else {
                if (c == '\n') line_++;
                out += c;
                pos_++;
            }
        }
        if (depth != 0) {
            fail(std::string("Unclosed ") + what + " { ... } block", startLine);
        }
        return out;
    }

    // The widest integers Nexa exposes are 64-bit (`long` / `unsigned long` / `size_t`),
    // so a literal must fit u64, or i64 when it carries a leading '-'. Out-of-range
    // literals used to be copied verbatim into the generated C++, where the user got a
    // raw clang "integer literal is too large" error pointing at machine-written code.
    void checkIntegerRange(const std::string& text, size_t line) const {
        bool negative = !text.empty() && text[0] == '-';
        size_t i = negative ? 1 : 0;
        int base = 10;
        if (text.size() >= i + 2 && text[i] == '0' && (text[i + 1] == 'x' || text[i + 1] == 'X')) {
            base = 16;
            i += 2;
            if (i >= text.size()) {
                fail("Hexadecimal literal '" + text + "' has no digits", line);
            }
        } else if (text.size() >= i + 2 && text[i] == '0') {
            // The literal is copied through to C++, where a leading 0 means octal.
            // Read it the same way so the range check matches the emitted value and
            // so an out-of-octal-range digit is a Nexa error instead of a clang one.
            base = 8;
            i++;
        }

        const unsigned long long uMax = std::numeric_limits<unsigned long long>::max();
        // Magnitude of the most negative i64; `-9223372036854775808` is in range.
        const unsigned long long negMax = 9223372036854775808ULL;
        const unsigned long long limit = negative ? negMax : uMax;

        unsigned long long value = 0;
        bool overflow = false;
        for (; i < text.size() && !overflow; i++) {
            int d = hexValue(text[i]);
            if (d < 0) break;  // scanNumber only ever produces digits for the base it scanned
            if (d >= base) {
                if (base == 8) {
                    fail("Invalid digit '" + std::string(1, text[i]) + "' in octal literal '" +
                             text + "' (a leading 0 makes a literal octal, as in C)",
                         line);
                }
                break;
            }
            if (value > (uMax - static_cast<unsigned long long>(d)) / base) {
                overflow = true;  // past u64 entirely, so past every limit we check
                break;
            }
            value = value * base + static_cast<unsigned long long>(d);
        }
        if (overflow || value > limit) {
            fail("Integer literal '" + text + "' is out of range for a 64-bit integer (" +
                     (negative ? std::string("min -9223372036854775808")
                               : "max " + std::to_string(uMax)) + ")",
                 line);
        }
    }

    // Digits of one kind, with single _ between two of them (1_000_000) left out
    // of the text: the emitted C++ and every later reader see plain digits.
    template <class IsDigitFn>
    void scanDigitRun(std::string& text, IsDigitFn isD) {
        while (pos_ < source_.size()) {
            const char c = source_[pos_];
            if (isD(c)) {
                text += c;
                pos_++;
            } else if (c == '_' && !text.empty() && isD(text.back()) && pos_ + 1 < source_.size() &&
                       isD(source_[pos_ + 1])) {
                pos_++;
            } else {
                break;
            }
        }
    }

    // e3, E-2, e+10 after a float's digits; only when a digit follows, so 2em stays 2 em.
    bool scanExponent(std::string& text) {
        if (pos_ >= source_.size() || (source_[pos_] != 'e' && source_[pos_] != 'E')) return false;
        size_t k = pos_ + 1;
        if (k < source_.size() && (source_[k] == '+' || source_[k] == '-')) k++;
        if (k >= source_.size() || !isDigit(source_[k])) return false;
        text.append(source_, pos_, k - pos_);
        pos_ = k;
        scanDigitRun(text, isDigit);
        return true;
    }

    Token scanNumber() {
        size_t startLine = line_;
        std::string text;
        if (source_[pos_] == '-') {
            text += '-';
            pos_++;
        }
        auto isHex = [](char c) { return std::isxdigit(static_cast<unsigned char>(c)) != 0; };
        if (pos_ < source_.size() && source_[pos_] == '0' && pos_ + 1 < source_.size() &&
            (source_[pos_ + 1] == 'x' || source_[pos_ + 1] == 'X')) {
            text.append(source_, pos_, 2);
            pos_ += 2;
            scanDigitRun(text, isHex);
            checkIntegerRange(text, startLine);
            return {TokenType::Number, text, startLine};
        }
        if (pos_ < source_.size() && source_[pos_] == '0' && pos_ + 1 < source_.size() &&
            (source_[pos_ + 1] == 'b' || source_[pos_ + 1] == 'B')) {
            // 0b101: written out as the same number in hex, which C++ types the way it
            // types any non-decimal literal and every reader of the text already parses.
            pos_ += 2;
            std::string bits;
            scanDigitRun(bits, [](char c) { return c == '0' || c == '1'; });
            if (bits.empty() || (pos_ < source_.size() && isDigit(source_[pos_]))) {
                fail("Binary literal '" + text + "0b" + bits +
                         (pos_ < source_.size() && isDigit(source_[pos_]) ? std::string(1, source_[pos_]) : "") +
                         "' takes only the digits 0 and 1",
                     startLine);
            }
            size_t first = bits.find('1');
            if (first == std::string::npos) first = bits.size() - 1;
            bits = bits.substr(first);
            if (bits.size() > 64) {
                fail("Integer literal '" + text + "0b" + bits + "' is out of range for a 64-bit integer", startLine);
            }
            std::string hex;
            const size_t lead = bits.size() % 4;
            for (size_t i = 0; i < bits.size();) {
                const size_t n = (i == 0 && lead) ? lead : 4;
                int v = 0;
                for (size_t j = 0; j < n; j++) v = v * 2 + (bits[i + j] - '0');
                hex += "0123456789abcdef"[v];
                i += n;
            }
            text += "0x" + hex;
            checkIntegerRange(text, startLine);
            return {TokenType::Number, text, startLine};
        }
        scanDigitRun(text, isDigit);
        bool isFloat = false;
        if (pos_ < source_.size() && source_[pos_] == '.' && pos_ + 1 < source_.size() && isDigit(source_[pos_ + 1])) {
            text += '.';
            pos_++;
            scanDigitRun(text, isDigit);
            isFloat = true;
        }
        if (scanExponent(text)) isFloat = true;
        if (isFloat) return {TokenType::Float, text, startLine};
        checkIntegerRange(text, startLine);
        return {TokenType::Number, text, startLine};
    }

    Token scanChar() {
        size_t startLine = line_;
        pos_++;
        if (pos_ >= source_.size()) fail("Unterminated character literal", startLine);
        std::string value;
        if (source_[pos_] == '\\') {
            pos_++;
            if (pos_ >= source_.size()) fail("Unterminated character literal", startLine);
            char c = source_[pos_++];
            char decoded;
            if (decodeSimpleEscape(c, decoded)) {
                value = std::string(1, decoded);
            } else if (c == 'x' || c == 'X') {
                value = std::string(1, scanHexEscape(startLine, "character literal"));
            } else {
                fail("Unknown escape sequence '" + describeEscape(c) + "' in character literal",
                     startLine);
            }
        } else {
            if (source_[pos_] == '\n') fail("Unterminated character literal", startLine);
            value = std::string(1, source_[pos_++]);
        }
        if (pos_ < source_.size() && source_[pos_] == '\'') {
            pos_++;
        } else {
            fail("Unterminated character literal", startLine);
        }
        return {TokenType::Char, value, startLine};
    }

    Token scanFloatFromDot() {
        size_t startLine = line_;
        std::string text = "0.";
        pos_++;
        scanDigitRun(text, isDigit);
        scanExponent(text);
        return {TokenType::Float, text, startLine};
    }
};

}  // namespace nexa
