#pragma once

#include <iostream>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>
#include <utility>
#include <filesystem>
#include <cstdlib>
#include <cstdio>
#include <algorithm>
#include <map>
#include <cctype>
#include <cstdint>
#include <cstring>
#include <functional>

namespace nexa {
namespace pkg {

namespace fs = std::filesystem;

// ----------------------------------------------------------------------------
// Paths
// ----------------------------------------------------------------------------
static std::string getHome() {
#ifdef _WIN32
    const char* h = std::getenv("USERPROFILE");
    return h ? h : ".";
#else
    const char* h = std::getenv("HOME");
    return h ? h : "/tmp";
#endif
}

static std::string getPackagesDir() {
    return (fs::path(getHome()) / ".nexa" / "packages").string();
}

// ----------------------------------------------------------------------------
// Shell helpers
// ----------------------------------------------------------------------------
// Run a command and capture trimmed stdout (empty on failure).
static std::string runCapture(const std::string& cmd) {
    std::string out;
#ifdef _WIN32
    FILE* p = _popen((cmd + " 2>NUL").c_str(), "r");
#else
    FILE* p = popen((cmd + " 2>/dev/null").c_str(), "r");
#endif
    if (!p) return out;
    char buf[512];
    while (fgets(buf, sizeof(buf), p)) out += buf;
#ifdef _WIN32
    _pclose(p);
#else
    pclose(p);
#endif
    while (!out.empty() && (out.back() == '\n' || out.back() == '\r')) out.pop_back();
    return out;
}

// fs::remove_all, for a directory a git clone has been in. git marks its pack
// files read-only, and on Windows a read-only file cannot be deleted: remove_all
// stops at the first one and leaves the directory behind -- and the next clone
// into it fails, because git will not clone into a directory that is not
// empty. Every file is made writable first.
static void removeTree(const fs::path& p) {
    std::error_code ec;
    if (!fs::exists(p, ec)) return;
    for (auto it = fs::recursive_directory_iterator(p, ec);
         !ec && it != fs::recursive_directory_iterator(); it.increment(ec)) {
        std::error_code pec;
        fs::permissions(it->path(), fs::perms::owner_write, fs::perm_options::add, pec);
    }
    fs::remove_all(p, ec);
}

static bool gitAvailable() {
    return !runCapture("git --version").empty();
}

// Runs a command with its output and errors captured together; returns its
// exit status (0 is success). For git, whose own words are the only account of
// why a fetch failed: no such repository, no network, no such tag.
static int runLogged(const std::string& cmd, std::string& out) {
    out.clear();
#ifdef _WIN32
    FILE* p = _popen((cmd + " 2>&1").c_str(), "r");
#else
    FILE* p = popen((cmd + " 2>&1").c_str(), "r");
#endif
    if (!p) return -1;
    char buf[512];
    while (fgets(buf, sizeof(buf), p)) out += buf;
#ifdef _WIN32
    return _pclose(p);
#else
    return pclose(p);
#endif
}

static void showToolError(const std::string& what, const std::string& out) {
    std::cerr << "[nexapkg] " << what << "\n";
    std::istringstream in(out);
    std::string line;
    int n = 0;
    while (std::getline(in, line) && n < 12) {
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
        if (line.empty()) continue;
        std::cerr << "  git: " << line << "\n";
        n++;
    }
}

static std::string shellQuote(const std::string& s) { return "\"" + s + "\""; }

// ----------------------------------------------------------------------------
// Minimal JSON helpers
// ----------------------------------------------------------------------------
static std::string jsonEscape(const std::string& s) {
    std::string out;
    for (char c : s) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\t': out += "\\t"; break;
            case '\r': out += "\\r"; break;
            default: out += c; break;
        }
    }
    return out;
}

static bool parseJsonString(const std::string& s, size_t& i, std::string& out) {
    while (i < s.size() && (s[i] == ' ' || s[i] == '\t' || s[i] == '\n' || s[i] == '\r')) i++;
    if (i >= s.size() || s[i] != '"') return false;
    i++;
    out.clear();
    while (i < s.size() && s[i] != '"') {
        if (s[i] == '\\') {
            i++;
            if (i < s.size()) {
                char e = s[i++];
                switch (e) {
                    case 'n': out += '\n'; break;
                    case 't': out += '\t'; break;
                    case 'r': out += '\r'; break;
                    default: out += e; break;
                }
            }
        } else {
            out += s[i++];
        }
    }
    if (i < s.size()) i++;
    return true;
}

// Extract a top-level "key": "value" string field.
// A JSON array of strings, for the manifest fields that take a list.
static std::vector<std::string> findStringArray(const std::string& content, const std::string& key) {
    std::vector<std::string> out;
    std::string needle = "\"" + key + "\"";
    size_t i = content.find(needle);
    if (i == std::string::npos) return out;
    i += needle.size();
    auto skip = [&]() {
        while (i < content.size()) {
            const char c = content[i];
            if (c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == ':' || c == ',') i++;
            else break;
        }
    };
    skip();
    if (i >= content.size() || content[i] != '[') return out;
    i++;
    while (i < content.size()) {
        skip();
        if (i >= content.size() || content[i] == ']') break;
        std::string v;
        if (!parseJsonString(content, i, v)) break;
        if (!v.empty()) out.push_back(v);
    }
    return out;
}

static std::string findStringField(const std::string& content, const std::string& key) {
    std::string needle = "\"" + key + "\"";
    size_t i = content.find(needle);
    if (i == std::string::npos) return "";
    i += needle.size();
    while (i < content.size() && (content[i] == ' ' || content[i] == '\t' || content[i] == ':')) i++;
    std::string val;
    if (i < content.size() && content[i] == '"') {
        parseJsonString(content, i, val);
    }
    return val;
}

static bool jsonSpace(char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r'; }

// Just past the ':' of one of the outermost object's own keys, or npos. Keys
// inside nested objects and lists -- a "dll" entry's "output" -- are not the
// manifest's, and a plain find() would take them for it.
static size_t findTopKey(const std::string& s, const std::string& key) {
    int depth = 0;
    size_t i = 0;
    while (i < s.size()) {
        const char c = s[i];
        if (c == '"') {
            std::string k;
            parseJsonString(s, i, k);
            if (depth == 1) {
                size_t j = i;
                while (j < s.size() && jsonSpace(s[j])) j++;
                if (j < s.size() && s[j] == ':') {
                    if (k == key) return j + 1;
                    i = j + 1;
                }
            }
            continue;
        }
        if (c == '{' || c == '[') depth++;
        else if (c == '}' || c == ']') depth--;
        i++;
    }
    return std::string::npos;
}

// Where the JSON value starting at s[i] ends: past its closing quote or bracket.
static size_t jsonValueEnd(const std::string& s, size_t i) {
    if (i >= s.size()) return i;
    if (s[i] == '"') {
        std::string skip;
        parseJsonString(s, i, skip);
        return i;
    }
    if (s[i] != '{' && s[i] != '[') {
        while (i < s.size() && s[i] != ',' && s[i] != '}' && s[i] != ']' && !jsonSpace(s[i])) i++;
        return i;
    }
    int depth = 0;
    while (i < s.size()) {
        const char c = s[i];
        if (c == '"') {
            std::string skip;
            parseJsonString(s, i, skip);
            continue;
        }
        if (c == '{' || c == '[') depth++;
        else if ((c == '}' || c == ']') && --depth == 0) return i + 1;
        i++;
    }
    return i;
}

static std::string topStringField(const std::string& s, const std::string& key) {
    size_t i = findTopKey(s, key);
    if (i == std::string::npos) return "";
    while (i < s.size() && jsonSpace(s[i])) i++;
    std::string v;
    if (i < s.size() && s[i] == '"') parseJsonString(s, i, v);
    return v;
}

// A top-level value exactly as written -- true, false, a number, a quoted
// string -- or "" when the key is absent.
static std::string topRawField(const std::string& s, const std::string& key) {
    size_t i = findTopKey(s, key);
    if (i == std::string::npos) return "";
    while (i < s.size() && jsonSpace(s[i])) i++;
    return s.substr(i, jsonValueEnd(s, i) - i);
}

static std::vector<std::string> topStringArray(const std::string& s, const std::string& key) {
    size_t i = findTopKey(s, key);
    if (i == std::string::npos) return {};
    // findStringArray reads from the key on: hand it the key and what follows.
    return findStringArray("\"" + key + "\"" + s.substr(i), key);
}

// One library or object "NexaC build" makes: an entry of "dll", "staticLib"
// or "object" in nexapkg.json.
struct DllSpec {
    std::string source; // the .nxa, relative to the project
    std::string output; // base name or path; empty means the source's stem
};

// ----------------------------------------------------------------------------
// Manifest (nexapkg.json)
// ----------------------------------------------------------------------------
struct Manifest {
    std::string name = "myapp";
    std::string version;
    std::string entry;   // .nxa entry file for NexaC build (e.g. main.nxa)
    std::string output;  // executable base name or path for NexaC build (-o)
    // "dll": the shared libraries (.dll / .so / .dylib) to build beside the
    // program. One path, with "dllOutput" naming it if its stem should not:
    //     "dll": "src/plugin.nxa", "dllOutput": "Plugin"
    // or a list of paths and { "source", "output" } objects:
    //     "dll": ["src/a.nxa", { "source": "src/b.nxa", "output": "B" }]
    std::vector<DllSpec> dlls;
    // The "dll" value (and "dllOutput") exactly as written, so nexapkg rewriting
    // the manifest keeps the list -- and its layout -- even when it is malformed.
    std::string dllRaw;
    std::string dllOutputRaw;
    // "staticLib" (.lib / .a archives) and "object" (.o files): the same shapes
    // as "dll", without a separate "...Output" key. Like "dll", each is built
    // for this machine and for every entry of "targets".
    std::vector<DllSpec> staticLibs, objects;
    std::string staticLibRaw, objectRaw;
    // What is wrong with "dll", "staticLib" or "object", one line each;
    // "NexaC build" refuses to go on.
    std::vector<std::string> dllProblems;
    // Build settings live here rather than behind command-line flags: how a
    // project is built is a property of the project, not of the line someone
    // happened to type.
    //
    // x11 -- what a Linux std/gfx or std/ui executable does about Xlib:
    //   "embed"  (the default) compiles NexaC's own X11 client in
    //            (X11WireRuntime.hpp), so the program runs on a machine with no
    //            libX11.so at all: a container, an appliance image, a box with
    //            no desktop. Costs roughly 16KB; until 0.1.17 it was a static
    //            libX11 baked in, and 1.1MB.
    //   "system" links the system libX11, as std/gfx3d always has. About 16KB
    //            smaller, and libX11.so has to be there when it runs.
    // Empty means unset, which reads as "embed".
    //
    // Only for a build aimed at the machine NexaC is running on. A cross build
    // from "targets" goes through nexa::target::buildProgram, which always
    // uses the client, so this is not consulted there.
    //
    // "embed" is the default on purpose, and not merely because it is what
    // NexaC did first: Nexa is advertised as running on anything, and a 23KB
    // program that will not start on a machine without libX11.so is not that.
    // The small build is the one a project opts into, knowing where it ships.
    // Settled 2026-11-06; size alone is not a reason to turn this around.
    std::string x11;
    std::string libc;  // "glibc" (the default) or "musl": the C library a Linux program is built on
    std::string relro;  // "relro": true (the default) or false, as written: a glibc program's RELRO
    // targets -- extra platforms "NexaC build" should produce as well as the
    // host's. Names are the ones --target already knows, from
    // "nexapkg target list", plus "windows" and "wasm" which are built in.
    // The host build always happens, so it is not named here.
    std::vector<std::string> targets;
    // assets -- files and folders, relative to the manifest, that a browser
    // build (--wasm, or "wasm" in targets) carries inside it, at the same
    // relative paths: file.read("data/level1.txt") and gfx3d.texture(
    // "textures/stone.jpg") then find them in the page as they do on disk.
    // A page has no disk to read; native builds read the real files and
    // need nothing from this.
    std::vector<std::string> assets;
    // Ordered include-path -> source (source may carry a trailing @ref).
    std::vector<std::pair<std::string, std::string>> deps;

    int indexOf(const std::string& includePath) const {
        for (size_t k = 0; k < deps.size(); k++) if (deps[k].first == includePath) return (int)k;
        return -1;
    }
    void set(const std::string& includePath, const std::string& source) {
        int k = indexOf(includePath);
        if (k >= 0) deps[(size_t)k].second = source;
        else deps.emplace_back(includePath, source);
    }
    bool erase(const std::string& includePath) {
        int k = indexOf(includePath);
        if (k < 0) return false;
        deps.erase(deps.begin() + k);
        return true;
    }
};

// A "dll", "staticLib" or "object" value: one path, or a list of paths and
// { "source", "output" } objects. single is the output a lone path gets ("dllOutput").
static void readBuildList(const std::string& content, const std::string& key, const std::string& single,
                          bool singleGiven, std::vector<DllSpec>& out, std::string& raw,
                          std::vector<std::string>& problems) {
    out.clear();
    raw.clear();
    const std::string q = "\"" + key + "\"";
    size_t i = findTopKey(content, key);
    if (i == std::string::npos) {
        if (singleGiven) problems.push_back("\"" + key + "Output\" names a library, but there is no " + q);
        return;
    }
    while (i < content.size() && jsonSpace(content[i])) i++;
    const size_t end = jsonValueEnd(content, i);
    raw = content.substr(i, end - i);
    if (i < content.size() && content[i] == '"') {
        DllSpec d;
        parseJsonString(content, i, d.source);
        d.output = single;
        if (d.source.empty()) problems.push_back(q + " is empty");
        else out.push_back(d);
        return;
    }
    if (i >= content.size() || content[i] != '[') {
        problems.push_back(q + " must be a path or a list of them");
        return;
    }
    if (singleGiven) {
        problems.push_back("\"" + key + "Output\" goes with a single " + q + "; in a list, name each one with "
                           "{ \"source\": \"...\", \"output\": \"...\" }");
    }
    i++;
    int n = 0;
    while (i < end) {
        while (i < end && (jsonSpace(content[i]) || content[i] == ',')) i++;
        if (i >= end || content[i] == ']') break;
        n++;
        const size_t itemEnd = jsonValueEnd(content, i);
        DllSpec d;
        if (content[i] == '"') {
            parseJsonString(content, i, d.source);
        } else if (content[i] == '{') {
            const std::string obj = content.substr(i, itemEnd - i);
            d.source = topStringField(obj, "source");
            d.output = topStringField(obj, "output");
        } else {
            problems.push_back(q + " entry " + std::to_string(n) +
                               " must be a path or { \"source\": \"...\", \"output\": \"...\" }");
            i = itemEnd;
            continue;
        }
        i = itemEnd;
        if (d.source.empty()) {
            problems.push_back(q + " entry " + std::to_string(n) + " has no \"source\"");
            continue;
        }
        out.push_back(d);
    }
    if (n == 0) problems.push_back(q + " is an empty list");
}

static void readDlls(const std::string& content, Manifest& m) {
    m.dllProblems.clear();
    m.dllOutputRaw.clear();
    std::string dllOutput;
    size_t o = findTopKey(content, "dllOutput");
    if (o != std::string::npos) {
        while (o < content.size() && jsonSpace(content[o])) o++;
        m.dllOutputRaw = content.substr(o, jsonValueEnd(content, o) - o);
        if (o < content.size() && content[o] == '"') parseJsonString(content, o, dllOutput);
        else m.dllProblems.push_back("\"dllOutput\" must be a string");
    }
    readBuildList(content, "dll", dllOutput, o != std::string::npos, m.dlls, m.dllRaw, m.dllProblems);
    readBuildList(content, "staticLib", "", false, m.staticLibs, m.staticLibRaw, m.dllProblems);
    readBuildList(content, "object", "", false, m.objects, m.objectRaw, m.dllProblems);
}

static bool readManifest(const fs::path& path, Manifest& m) {
    std::ifstream f(path);
    if (!f) return false;
    std::string content((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    f.close();

    std::string nm = topStringField(content, "name");
    if (!nm.empty()) m.name = nm;
    m.version = topStringField(content, "version");
    m.entry = topStringField(content, "entry");
    m.output = topStringField(content, "output");
    m.x11 = topStringField(content, "x11");
    m.libc = topStringField(content, "libc");
    m.relro = topRawField(content, "relro");
    m.targets = topStringArray(content, "targets");
    m.assets = topStringArray(content, "assets");
    if (m.assets.empty()) {
        const std::string one = topStringField(content, "assets");
        if (!one.empty()) m.assets.push_back(one);
    }
    readDlls(content, m);

    m.deps.clear();
    size_t i = content.find("\"dependencies\"");
    if (i != std::string::npos) {
        i = content.find('{', i);
        if (i != std::string::npos) {
            i++;
            while (i < content.size()) {
                while (i < content.size() && (content[i] == ' ' || content[i] == '\t' || content[i] == '\n' ||
                                              content[i] == '\r' || content[i] == ':' || content[i] == ',')) i++;
                if (i >= content.size() || content[i] == '}') break;
                std::string key, val;
                if (!parseJsonString(content, i, key)) break;
                while (i < content.size() && (content[i] == ' ' || content[i] == '\t' || content[i] == ':' ||
                                              content[i] == ',' || content[i] == '\n' || content[i] == '\r')) i++;
                if (!parseJsonString(content, i, val)) break;
                m.set(key, val);
            }
        }
    }
    return true;
}

static void writeManifest(const fs::path& path, const Manifest& m) {
    std::ostringstream out;
    out << "{\n";
    out << "  \"name\": \"" << jsonEscape(m.name) << "\",\n";
    if (!m.version.empty()) out << "  \"version\": \"" << jsonEscape(m.version) << "\",\n";
    if (!m.entry.empty()) out << "  \"entry\": \"" << jsonEscape(m.entry) << "\",\n";
    if (!m.output.empty()) out << "  \"output\": \"" << jsonEscape(m.output) << "\",\n";
    if (!m.dllRaw.empty()) out << "  \"dll\": " << m.dllRaw << ",\n";
    if (!m.dllOutputRaw.empty()) out << "  \"dllOutput\": " << m.dllOutputRaw << ",\n";
    if (!m.staticLibRaw.empty()) out << "  \"staticLib\": " << m.staticLibRaw << ",\n";
    if (!m.objectRaw.empty()) out << "  \"object\": " << m.objectRaw << ",\n";
    if (!m.x11.empty()) out << "  \"x11\": \"" << jsonEscape(m.x11) << "\",\n";
    if (!m.libc.empty()) out << "  \"libc\": \"" << jsonEscape(m.libc) << "\",\n";
    if (!m.relro.empty()) out << "  \"relro\": " << m.relro << ",\n";
    if (!m.targets.empty()) {
        out << "  \"targets\": [";
        for (size_t k = 0; k < m.targets.size(); k++) {
            out << (k == 0 ? "" : ", ") << "\"" << jsonEscape(m.targets[k]) << "\"";
        }
        out << "],\n";
    }
    if (!m.assets.empty()) {
        out << "  \"assets\": [";
        for (size_t k = 0; k < m.assets.size(); k++) {
            out << (k == 0 ? "" : ", ") << "\"" << jsonEscape(m.assets[k]) << "\"";
        }
        out << "],\n";
    }
    out << "  \"dependencies\": {";
    for (size_t k = 0; k < m.deps.size(); k++) {
        out << (k == 0 ? "\n" : ",\n");
        out << "    \"" << jsonEscape(m.deps[k].first) << "\": \"" << jsonEscape(m.deps[k].second) << "\"";
    }
    out << (m.deps.empty() ? "}\n" : "\n  }\n");
    out << "}\n";
    std::ofstream(path) << out.str();
}

// ----------------------------------------------------------------------------
// Lockfile (nexapkg.lock)
// ----------------------------------------------------------------------------
struct LockEntry {
    std::string source;  // resolved source (with @ref if any)
    std::string commit;  // resolved git commit SHA (empty for local deps)
    std::string via;     // the package that asked for it; empty for the project's own
};

struct Lock {
    std::vector<std::pair<std::string, LockEntry>> entries;  // ordered by include path

    LockEntry* find(const std::string& includePath) {
        for (auto& e : entries) if (e.first == includePath) return &e.second;
        return nullptr;
    }
    void set(const std::string& includePath, const LockEntry& le) {
        for (auto& e : entries) {
            if (e.first == includePath) { e.second = le; return; }
        }
        entries.emplace_back(includePath, le);
    }
    void erase(const std::string& includePath) {
        for (size_t k = 0; k < entries.size(); k++) {
            if (entries[k].first == includePath) { entries.erase(entries.begin() + k); return; }
        }
    }
};

static void readLock(const fs::path& path, Lock& lk) {
    std::ifstream f(path);
    if (!f) return;
    std::string content((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    f.close();
    size_t i = content.find('{');
    if (i == std::string::npos) return;
    i++;
    while (i < content.size()) {
        while (i < content.size() && (content[i] == ' ' || content[i] == '\t' || content[i] == '\n' ||
                                      content[i] == '\r' || content[i] == ',')) i++;
        if (i >= content.size() || content[i] == '}') break;
        std::string key;
        if (!parseJsonString(content, i, key)) break;
        // value is an object { "source": "...", "commit": "..." }
        size_t objStart = content.find('{', i);
        size_t objEnd = content.find('}', objStart);
        if (objStart == std::string::npos || objEnd == std::string::npos) break;
        std::string obj = content.substr(objStart, objEnd - objStart + 1);
        LockEntry le;
        le.source = findStringField(obj, "source");
        le.commit = findStringField(obj, "commit");
        le.via = findStringField(obj, "via");
        lk.set(key, le);
        i = objEnd + 1;
    }
}

static void writeLock(const fs::path& path, const Lock& lk) {
    if (lk.entries.empty()) {
        std::error_code ec;
        fs::remove(path, ec);
        return;
    }
    std::ostringstream out;
    out << "{\n";
    for (size_t k = 0; k < lk.entries.size(); k++) {
        out << "  \"" << jsonEscape(lk.entries[k].first) << "\": { \"source\": \""
            << jsonEscape(lk.entries[k].second.source) << "\"";
        if (!lk.entries[k].second.commit.empty()) {
            out << ", \"commit\": \"" << jsonEscape(lk.entries[k].second.commit) << "\"";
        }
        if (!lk.entries[k].second.via.empty()) {
            out << ", \"via\": \"" << jsonEscape(lk.entries[k].second.via) << "\"";
        }
        out << " }" << (k + 1 < lk.entries.size() ? "," : "") << "\n";
    }
    out << "}\n";
    std::ofstream(path) << out.str();
}

// ----------------------------------------------------------------------------
// Source spec parsing
// ----------------------------------------------------------------------------
struct ResolvedSpec {
    std::string includePath;  // default dependency key
    std::string source;       // stored in manifest (url@ref, file:abs, or global name)
    bool isLocal = false;
};

// A local package's source: file:<path>. A file:// URL is a git repository.
static bool isLocalSource(const std::string& s) {
    return s.rfind("file:", 0) == 0 && s.rfind("file://", 0) != 0;
}

// Split a stored source "url@ref" into (url, ref). Local/url sources have no '@'.
static void splitSourceRef(const std::string& source, std::string& url, std::string& ref) {
    url = source;
    ref.clear();
    if (isLocalSource(source)) return;  // local path, never split
    size_t at = source.rfind('@');
    // An '@' before the last '/' or ':' is a user name (git@host:owner/repo), not a ref.
    size_t lastSlash = source.find_last_of("/:");
    const bool fullUrl = source.find("://") != std::string::npos || source.rfind("git@", 0) == 0;
    if (at != std::string::npos && at > 0 && (!fullUrl || (lastSlash != std::string::npos && at > lastSlash))) {
        url = source.substr(0, at);
        ref = source.substr(at + 1);
    }
}

static std::string stripNxa(std::string s) {
    if (s.size() > 4 && s.substr(s.size() - 4) == ".nxa") s = s.substr(0, s.size() - 4);
    return s;
}

// Turn a user-provided spec into a resolved (includePath, source).
// Forms: owner/repo[@ref]  https://...[@ref]  ./local/path  <global-name>
static ResolvedSpec resolveSpec(const std::string& spec, const fs::path& projBase) {
    ResolvedSpec r;
    // Local path. Kept relative to the project when it can be, so the manifest
    // means the same thing on every machine the project is checked out on.
    const std::string path = isLocalSource(spec) ? spec.substr(5) : spec;
    if (isLocalSource(spec) || path.rfind("./", 0) == 0 || path.rfind("../", 0) == 0 ||
        path.rfind(".\\", 0) == 0 || path.rfind("..\\", 0) == 0 ||
        (!path.empty() && (path[0] == '/' || (path.size() > 1 && path[1] == ':')))) {
        fs::path localPath = fs::path(path).is_absolute() ? fs::path(path) : (projBase / path);
        std::error_code ec;
        const fs::path abs = fs::absolute(localPath, ec).lexically_normal();
        const fs::path rel = abs.lexically_relative(fs::absolute(projBase, ec).lexically_normal());
        std::string name = abs.filename().string();
        if (name.empty()) name = abs.parent_path().filename().string();
        r.includePath = stripNxa(name);
        r.source = "file:" + (rel.empty() ? abs.generic_string() : rel.generic_string());
        r.isLocal = true;
        return r;
    }
    // Remote: split optional @ref. A full URL (https://, file://, ssh://,
    // git@host:...) has a ref only after its last '/': an '@' before that is a user name.
    std::string base = spec, ref;
    const bool fullUrl = spec.find("://") != std::string::npos || spec.rfind("git@", 0) == 0;
    size_t at = spec.rfind('@');
    if (at != std::string::npos && at > 0) {
        size_t lastSlash = spec.find_last_of("/:");
        if (!fullUrl || (lastSlash != std::string::npos && at > lastSlash)) {
            base = spec.substr(0, at);
            ref = spec.substr(at + 1);
        }
    }
    std::string url;
    if (fullUrl) {
        url = base;
    } else if (base.find('/') != std::string::npos) {
        url = "https://github.com/" + base;
    } else {
        // bare name: a global package
        url = base;
    }
    size_t slash = base.rfind('/');
    std::string name = slash != std::string::npos ? base.substr(slash + 1) : base;
    if (name.size() > 4 && name.substr(name.size() - 4) == ".git") name.resize(name.size() - 4);
    r.includePath = stripNxa(name);
    r.source = ref.empty() ? url : (url + "@" + ref);
    return r;
}

// ----------------------------------------------------------------------------
// Copying a package in: only what changed
// ----------------------------------------------------------------------------
// A file whose bytes are already there is left alone, so it keeps its time
// stamp: "NexaC build" decides what to rebuild by what changed, and a package
// copied again unchanged would otherwise rebuild everything that includes it.
static bool sameFile(const fs::path& a, const fs::path& b) {
    std::error_code ec;
    if (!fs::exists(b, ec) || fs::file_size(a, ec) != fs::file_size(b, ec)) return false;
    std::ifstream fa(a, std::ios::binary), fb(b, std::ios::binary);
    if (!fa || !fb) return false;
    char ba[8192], bb[8192];
    while (fa && fb) {
        fa.read(ba, sizeof(ba));
        fb.read(bb, sizeof(bb));
        if (fa.gcount() != fb.gcount() || std::memcmp(ba, bb, (size_t)fa.gcount()) != 0) return false;
    }
    return true;
}

// Returns how many files it wrote or removed.
static int copyIfChanged(const fs::path& src, const fs::path& dst) {
    if (sameFile(src, dst)) return 0;
    std::error_code ec;
    fs::permissions(dst, fs::perms::owner_write, fs::perm_options::add, ec);
    fs::copy_file(src, dst, fs::copy_options::overwrite_existing, ec);
    return 1;
}

// dst made to hold what src holds (.git aside). prune: also take away what src
// no longer has -- a file deleted from a package is gone from its install.
static int syncTree(const fs::path& src, const fs::path& dst, bool prune) {
    std::error_code ec;
    fs::create_directories(dst, ec);
    int changed = 0;
    for (const auto& e : fs::directory_iterator(src, ec)) {
        const std::string name = e.path().filename().string();
        if (name == ".git") continue;
        if (e.is_directory()) changed += syncTree(e.path(), dst / name, true);
        else changed += copyIfChanged(e.path(), dst / name);
    }
    if (prune) {
        std::vector<fs::path> gone;
        for (const auto& e : fs::directory_iterator(dst, ec)) {
            const std::string name = e.path().filename().string();
            if (name == ".git" || !fs::exists(src / name)) gone.push_back(e.path());
        }
        for (const fs::path& g : gone) {
            removeTree(g);
            changed++;
        }
    }
    return changed;
}

// ----------------------------------------------------------------------------
// The git cache: one mirror per repository, in ~/.nexa/cache/git
// ----------------------------------------------------------------------------
// Every install is a local clone of the mirror, so installing a package a
// second time -- in this project or any other -- fetches only what is new, and
// a locked commit the mirror already has installs with no network at all.
static fs::path gitCacheDir(const std::string& url) {
    uint32_t h = 2166136261u;
    for (unsigned char c : url) { h ^= c; h *= 16777619u; }
    std::string name;
    size_t from = url.find("://");
    for (char c : url.substr(from == std::string::npos ? 0 : from + 3)) {
        name += std::isalnum(static_cast<unsigned char>(c)) || c == '-' || c == '.' ? c : '_';
    }
    if (name.size() > 60) name = name.substr(name.size() - 60);
    char hex[9];
    std::snprintf(hex, sizeof(hex), "%08x", h);
    return fs::path(getHome()) / ".nexa" / "cache" / "git" / (name + "-" + hex);
}

static bool gitHasCommit(const fs::path& repo, const std::string& commit) {
    std::string out;
    return !commit.empty() && runLogged("git -C " + shellQuote(repo.string()) + " cat-file -e " + shellQuote(commit + "^{commit}"), out) == 0;
}

// The mirror of url, made or brought up to date. With want (a locked commit)
// the network is used only when the mirror does not have it yet.
static bool gitCacheReady(const std::string& url, const std::string& want, const std::string& includePath) {
    const fs::path c = gitCacheDir(url);
    std::string out;
    std::error_code ec;
    if (!fs::exists(c / "HEAD", ec)) {
        removeTree(c);
        fs::create_directories(c.parent_path(), ec);
        if (runLogged("git clone --mirror --quiet " + shellQuote(url) + " " + shellQuote(c.string()), out) != 0) {
            removeTree(c);
            showToolError("Failed to fetch " + includePath + " from " + url, out);
            return false;
        }
        return true;
    }
    if (gitHasCommit(c, want)) return true;
    if (runLogged("git -C " + shellQuote(c.string()) + " fetch --quiet --prune origin", out) != 0) {
        if (want.empty()) {
            std::cerr << "[nexapkg] Note: could not reach " << url << "; " << includePath
                      << " is installed from the copy fetched before\n";
            return true;
        }
        showToolError("Failed to fetch " + includePath + " from " + url, out);
        return false;
    }
    return true;
}

// What an install left behind: the source and commit, so the next install --
// "NexaC build" runs one every time -- knows whether there is anything to do.
static fs::path stateFile(const fs::path& pkgDir, const std::string& includePath) {
    std::string name;
    for (char c : includePath) name += (c == '/' || c == '\\') ? '_' : c;
    return pkgDir / ".nexapkg-state" / name;
}

static std::string readState(const fs::path& pkgDir, const std::string& includePath) {
    std::ifstream f(stateFile(pkgDir, includePath));
    std::string s((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    return s;
}

static void writeState(const fs::path& pkgDir, const std::string& includePath, const std::string& text) {
    std::error_code ec;
    fs::create_directories(stateFile(pkgDir, includePath).parent_path(), ec);
    std::ofstream(stateFile(pkgDir, includePath)) << text;
}

// The dependencies a package's own nexapkg.json names, with a local one made
// absolute against the folder that manifest is in (it means nothing anywhere else).
static std::vector<std::pair<std::string, std::string>> packageDeps(const fs::path& manifestDir) {
    std::vector<std::pair<std::string, std::string>> out;
    Manifest m;
    if (!readManifest(manifestDir / "nexapkg.json", m)) return out;
    for (const auto& [inc, src] : m.deps) {
        std::string s = src;
        if (isLocalSource(s)) {
            fs::path p(s.substr(5));
            if (p.is_relative()) p = manifestDir / p;
            std::error_code ec;
            s = "file:" + fs::absolute(p, ec).lexically_normal().generic_string();
        }
        out.emplace_back(inc, s);
    }
    return out;
}

// ----------------------------------------------------------------------------
// Install a single dependency into <pkgDir>/<includePath>
// Returns true on success; sets outCommit for git deps and outDeps to what the
// package itself depends on.
// ----------------------------------------------------------------------------
static bool installDep(const std::string& includePath, const std::string& source,
                       const fs::path& pkgDir, const fs::path& projBase,
                       const std::string& pinCommit, bool force, std::string& outCommit,
                       std::vector<std::pair<std::string, std::string>>* outDeps = nullptr,
                       bool quiet = false) {
    fs::path targetBase = pkgDir / includePath;
    const bool nested = includePath.find('/') != std::string::npos;
    fs::path targetParent = nested ? targetBase.parent_path() : targetBase;
    std::string moduleName = stripNxa(targetBase.filename().string());
    outCommit.clear();
    std::error_code ec;

    if (isLocalSource(source)) {
        // Local dependency: brought up to date every time, so local edits propagate.
        std::string pathStr = source.substr(5);
        fs::path path = fs::path(pathStr);
        if (path.is_relative()) path = (projBase / pathStr).lexically_normal();
        path = fs::absolute(path, ec);
        if (!fs::exists(path)) {
            std::cerr << "[nexapkg] Path not found for " << includePath << ": " << path.string() << "\n";
            return false;
        }
        int changed = 0;
        if (fs::is_directory(path)) {
            // A package under a name of its own is its folder, so what the source
            // dropped goes too; one placed inside a shared folder (add as net/http)
            // leaves that folder's other files alone.
            changed = syncTree(path, targetParent, !nested);
            if (outDeps) *outDeps = packageDeps(path);
        } else {
            fs::create_directories(targetParent, ec);
            std::string destName = moduleName;
            if (destName.size() < 4 || destName.substr(destName.size() - 4) != ".nxa") destName += ".nxa";
            changed = copyIfChanged(path, targetParent / destName);
        }
        writeState(pkgDir, includePath, source + "\n");
        if (!quiet || changed > 0) std::cout << "[nexapkg] Installed " << includePath << " (local)\n";
        return true;
    }

    // Git dependency
    std::string url, ref;
    splitSourceRef(source, url, ref);
    // A bare name is a package installed with --global: NexaC finds it in
    // ~/.nexa/packages, and there is nothing to fetch.
    if (url.find_first_of("/:\\") == std::string::npos) {
        if (fs::exists(fs::path(getPackagesDir()) / includePath, ec) ||
            fs::exists(fs::path(getPackagesDir()) / (includePath + ".nxa"), ec)) {
            return true;
        }
        std::cerr << "[nexapkg] " << includePath << " names the global package " << url
                  << ", which is not installed (nexapkg install --global <source>)\n";
        return false;
    }
    if (url.find("http") != 0 && url.find("git@") != 0 && url.find("ssh://") != 0 && url.find("file://") != 0) {
        url = "https://github.com/" + url;
    }

    // Already there, from this source (and at the locked commit when there is one).
    const std::string state = readState(pkgDir, includePath);
    std::string haveSource, haveCommit;
    {
        std::istringstream in(state);
        std::getline(in, haveSource);
        std::getline(in, haveCommit);
    }
    const bool present = fs::exists(targetBase, ec) && !fs::is_empty(targetBase, ec);
    const bool current = present && (state.empty() || (haveSource == source &&
                         (pinCommit.empty() || haveCommit.empty() || haveCommit.rfind(pinCommit, 0) == 0 ||
                          pinCommit.rfind(haveCommit, 0) == 0)));
    if (current && !force) {
        if (!quiet) std::cout << "[nexapkg] " << includePath << " already installed (use 'update' or --force)\n";
        outCommit = haveCommit.empty() ? pinCommit : haveCommit;
        if (outDeps && !nested) *outDeps = packageDeps(targetBase);
        return true;
    }
    if (!gitAvailable()) {
        std::cerr << "[nexapkg] git not found; cannot fetch " << includePath << "\n";
        return false;
    }
    if (!gitCacheReady(url, pinCommit, includePath)) return false;

    std::string tmpName = "nexapkg_";
    for (char c : includePath) tmpName += (c == '/') ? '_' : c;
    fs::path tmp = fs::temp_directory_path() / tmpName;
    removeTree(tmp);

    std::string out;
    const std::string cache = gitCacheDir(url).string();
    int ret;
    if (!pinCommit.empty()) {
        // The locked commit, whatever the branch or tag has moved on to since.
        ret = runLogged("git clone --quiet --no-checkout " + shellQuote(cache) + " " + shellQuote(tmp.string()), out);
        if (ret == 0) ret = runLogged("git -C " + shellQuote(tmp.string()) + " checkout --quiet --detach " + pinCommit, out);
        if (ret != 0) {
            removeTree(tmp);
            std::cerr << "[nexapkg] " << includePath << " is locked to commit " << pinCommit.substr(0, 7)
                      << ", which " << url << " no longer has (its history was rewritten?)\n";
            std::cerr << "[nexapkg] Tip: nexapkg update " << includePath << " moves the lock to what is there now\n";
            return false;
        }
    } else {
        ret = runLogged("git clone --quiet " + (ref.empty() ? std::string() : "--branch " + shellQuote(ref) + " ") +
                        shellQuote(cache) + " " + shellQuote(tmp.string()), out);
        if (ret != 0) {
            removeTree(tmp);
            showToolError("Failed to fetch " + includePath + " from " + url + (ref.empty() ? "" : ("@" + ref)), out);
            return false;
        }
    }

    outCommit = runCapture("git -C " + shellQuote(tmp.string()) + " rev-parse HEAD");
    if (outDeps) *outDeps = packageDeps(tmp);
    syncTree(tmp, targetParent, !nested);
    removeTree(tmp);
    writeState(pkgDir, includePath, source + "\n" + outCommit + "\n");
    std::cout << "[nexapkg] Installed " << includePath
              << (ref.empty() ? "" : (" @" + ref))
              << (outCommit.empty() ? "" : (" (" + outCommit.substr(0, 7) + ")")) << "\n";
    return true;
}

// ----------------------------------------------------------------------------
// Commands
// ----------------------------------------------------------------------------
static int cmdInit(const std::string& dir) {
    fs::path base = dir.empty() ? fs::current_path() : fs::path(dir);
    fs::path manifest = base / "nexapkg.json";
    if (fs::exists(manifest)) {
        std::cerr << "[nexapkg] nexapkg.json already exists.\n";
        return 1;
    }
    Manifest m;
    m.name = base.filename().empty() ? "myapp" : base.filename().string();
    writeManifest(manifest, m);
    std::cout << "[nexapkg] Created nexapkg.json (name: " << m.name << ")\n";
    return 0;
}

static int installAll(const std::string& dir, bool global, bool force, bool updateMode,
                      const std::string& onlyName, bool quiet);

// add: into the manifest and installed at once. A source that cannot be
// fetched (a typo in the name, a tag that is not there) is not kept.
static int cmdAdd(const std::string& spec, const std::string& dir, const std::string& asPath) {
    fs::path base = dir.empty() ? fs::current_path() : fs::path(dir);
    fs::path manifest = base / "nexapkg.json";
    Manifest m;
    if (!fs::exists(manifest)) {
        std::cerr << "[nexapkg] Run 'nexapkg init' first.\n";
        return 1;
    }
    readManifest(manifest, m);
    ResolvedSpec r = resolveSpec(spec, base);
    std::string key = asPath.empty() ? r.includePath : asPath;
    const Manifest before = m;
    m.set(key, r.source);
    writeManifest(manifest, m);
    if (installAll(base.string(), false, false, false, key, false) != 0) {
        writeManifest(manifest, before);
        std::cerr << "[nexapkg] " << key << " was not added\n";
        return 1;
    }
    std::cout << "[nexapkg] Added " << key << " <- " << r.source << "\n";
    return 0;
}

static int cmdRemove(const std::string& name, const std::string& dir) {
    fs::path base = dir.empty() ? fs::current_path() : fs::path(dir);
    fs::path manifest = base / "nexapkg.json";
    if (!fs::exists(manifest)) {
        std::cerr << "[nexapkg] nexapkg.json not found.\n";
        return 1;
    }
    Manifest m;
    readManifest(manifest, m);
    if (!m.erase(name)) {
        std::cerr << "[nexapkg] Dependency not found: " << name << "\n";
        return 1;
    }
    writeManifest(manifest, m);

    Lock lk;
    fs::path lockPath = base / "nexapkg.lock";
    readLock(lockPath, lk);
    lk.erase(name);
    writeLock(lockPath, lk);

    std::error_code ec;
    removeTree(base / ".nexa" / "packages" / name);
    std::cout << "[nexapkg] Removed " << name << "\n";
    return 0;
}

// Shared install/update worker. updateMode ignores the lock and re-fetches.
// The project's dependencies, and then theirs: each package's own nexapkg.json
// is read, and what it names is installed beside it. The project's own choice
// of a source wins over a package's, and every git package is locked. quiet:
// say only what changed (for "NexaC build", which runs this every time).
static int installAll(const std::string& dir, bool global, bool force, bool updateMode,
                      const std::string& onlyName, bool quiet = false) {
    fs::path projBase = dir.empty() ? fs::current_path() : fs::path(dir);
    fs::path manifest = projBase / "nexapkg.json";
    if (!fs::exists(manifest)) {
        std::cerr << "[nexapkg] nexapkg.json not found. Run 'nexapkg init' first.\n";
        return 1;
    }
    Manifest m;
    readManifest(manifest, m);

    fs::path pkgDir = global ? fs::path(getPackagesDir()) : (projBase / ".nexa" / "packages");
    std::error_code ec;
    fs::create_directories(pkgDir, ec);

    fs::path lockPath = projBase / "nexapkg.lock";
    Lock lk;
    readLock(lockPath, lk);

    struct Want { std::string inc, source, via; };
    std::vector<Want> queue;
    for (const auto& [inc, source] : m.deps) {
        if (onlyName.empty() || inc == onlyName) queue.push_back({inc, source, ""});
    }
    if (!onlyName.empty() && queue.empty()) {
        std::cerr << "[nexapkg] Dependency not found in manifest: " << onlyName << "\n";
        return 1;
    }
    std::map<std::string, std::string> chosen;  // include path -> source
    int failures = 0;
    for (size_t qi = 0; qi < queue.size(); qi++) {
        const Want w = queue[qi];
        auto have = chosen.find(w.inc);
        if (have != chosen.end()) {
            if (have->second != w.source) {
                std::cerr << "[nexapkg] Note: " << w.via << " wants " << w.inc << " from " << w.source
                          << ", but it comes from " << have->second << " (kept)\n";
            }
            continue;
        }
        chosen[w.inc] = w.source;
        std::string pinCommit;
        if (!updateMode) {
            if (LockEntry* le = lk.find(w.inc)) {
                if (le->source == w.source) pinCommit = le->commit;  // reproduce locked commit
            }
        }
        std::string commit;
        std::vector<std::pair<std::string, std::string>> sub;
        if (!installDep(w.inc, w.source, pkgDir, projBase, pinCommit, force || updateMode, commit, &sub, quiet)) {
            failures++;
            continue;
        }
        // Every package is recorded, a local one without a commit: the lock is
        // the whole tree, and who asked for each part of it.
        LockEntry le;
        le.source = w.source;
        le.commit = isLocalSource(w.source) ? "" : (commit.empty() ? pinCommit : commit);
        le.via = w.via;
        lk.set(w.inc, le);
        for (const auto& [inc, src] : sub) queue.push_back({inc, src, w.inc});
    }
    // A full install knows everything the project uses: what the lock holds
    // beyond that is left over from a dependency since dropped.
    if (onlyName.empty() && failures == 0) {
        std::vector<std::string> stale;
        for (const auto& e : lk.entries) if (!chosen.count(e.first)) stale.push_back(e.first);
        for (const std::string& s : stale) lk.erase(s);
    }
    if (!global) writeLock(lockPath, lk);
    return failures == 0 ? 0 : 1;
}

static int cmdList(const std::string& dir) {
    fs::path base = dir.empty() ? fs::current_path() : fs::path(dir);
    fs::path manifest = base / "nexapkg.json";
    if (!fs::exists(manifest)) {
        std::cerr << "[nexapkg] nexapkg.json not found.\n";
        return 1;
    }
    Manifest m;
    readManifest(manifest, m);
    Lock lk;
    readLock(base / "nexapkg.lock", lk);
    fs::path pkgDir = base / ".nexa" / "packages";

    std::cout << m.name << (m.version.empty() ? "" : (" " + m.version)) << "\n";
    if (m.deps.empty()) {
        std::cout << "  (no dependencies)\n";
        return 0;
    }
    auto show = [&](const std::string& k, const std::string& v, const std::string& indent) {
        std::error_code ec;
        bool installed = fs::exists(pkgDir / k, ec) && !fs::is_empty(pkgDir / k, ec);
        std::cout << indent << k << " <- " << v;
        if (LockEntry* le = lk.find(k)) {
            if (!le->commit.empty()) std::cout << " [" << le->commit.substr(0, 7) << "]";
        }
        std::cout << (installed ? "" : "  (not installed)") << "\n";
    };
    // Each package with what it brought in under it.
    std::function<void(const std::string&, const std::string&, int)> below = [&](const std::string& parent,
                                                                                   const std::string& indent, int depth) {
        if (depth > 16) return;
        for (const auto& e : lk.entries) {
            if (e.second.via != parent) continue;
            show(e.first, e.second.source, indent);
            below(e.first, indent + "  ", depth + 1);
        }
    };
    for (const auto& [k, v] : m.deps) {
        show(k, v, "  ");
        below(k, "    ", 0);
    }
    return 0;
}

// ----------------------------------------------------------------------------
// outdated: what upstream has that the lock does not
// ----------------------------------------------------------------------------
// A version tag: v1.2.3 or 1.2.3, read as numbers so 1.10 comes after 1.9.
static bool parseVersion(const std::string& t, std::vector<int>& out) {
    out.clear();
    size_t i = (!t.empty() && (t[0] == 'v' || t[0] == 'V')) ? 1 : 0;
    if (i >= t.size()) return false;
    int n = 0;
    bool digit = false;
    for (; i <= t.size(); i++) {
        if (i < t.size() && std::isdigit(static_cast<unsigned char>(t[i]))) { n = n * 10 + (t[i] - '0'); digit = true; }
        else if ((i == t.size() || t[i] == '.') && digit) { out.push_back(n); n = 0; digit = false; }
        else return false;
    }
    return !out.empty();
}

static int cmdOutdated(const std::string& dir) {
    fs::path base = dir.empty() ? fs::current_path() : fs::path(dir);
    if (!fs::exists(base / "nexapkg.json")) {
        std::cerr << "[nexapkg] nexapkg.json not found.\n";
        return 1;
    }
    Lock lk;
    readLock(base / "nexapkg.lock", lk);
    if (!gitAvailable()) {
        std::cerr << "[nexapkg] git not found; cannot ask the repositories\n";
        return 1;
    }
    int behind = 0, checked = 0;
    for (const auto& e : lk.entries) {
        const LockEntry& le = e.second;
        if (isLocalSource(le.source)) continue;  // a local package is always its latest
        std::string url, ref;
        splitSourceRef(le.source, url, ref);
        if (url.find("http") != 0 && url.find("git@") != 0 && url.find("ssh://") != 0 && url.find("file://") != 0) {
            url = "https://github.com/" + url;
        }
        std::string out;
        if (runLogged("git ls-remote " + shellQuote(url), out) != 0) {
            showToolError("Could not reach " + url + " for " + e.first, out);
            continue;
        }
        checked++;
        // ls-remote: "<sha>\t<ref>" a line. A tag's peeled line (^{}) names its commit.
        std::map<std::string, std::string> refs;
        std::istringstream in(out);
        std::string line;
        while (std::getline(in, line)) {
            size_t tab = line.find('\t');
            if (tab == std::string::npos) continue;
            std::string name = line.substr(tab + 1);
            while (!name.empty() && (name.back() == '\r' || name.back() == ' ')) name.pop_back();
            refs[name] = line.substr(0, tab);
        }
        auto lookup = [&](const std::string& r) -> std::string {
            for (const std::string& k : {"refs/tags/" + r + "^{}", "refs/tags/" + r, "refs/heads/" + r, r}) {
                auto it = refs.find(k);
                if (it != refs.end()) return it->second;
            }
            return "";
        };
        const std::string latest = lookup(ref.empty() ? "HEAD" : ref);
        // A newer version tag than the one pinned.
        std::string newer;
        std::vector<int> mine, best;
        if (!ref.empty() && parseVersion(ref, mine)) {
            best = mine;
            for (const auto& r : refs) {
                if (r.first.rfind("refs/tags/", 0) != 0 || r.first.find("^{}") != std::string::npos) continue;
                const std::string tag = r.first.substr(10);
                std::vector<int> v;
                if (parseVersion(tag, v) && v > best) { best = v; newer = tag; }
            }
        }
        const std::string have = le.commit.empty() ? "-------" : le.commit.substr(0, 7);
        std::cout << "  " << e.first << (ref.empty() ? "" : " @" + ref) << "  " << have;
        if (latest.empty()) {
            std::cout << "  (" << (ref.empty() ? "HEAD" : ref) << " not found upstream)";
            behind++;
        } else if (le.commit.empty() || latest.rfind(le.commit, 0) != 0) {
            std::cout << " -> " << latest.substr(0, 7) << "  update with: nexapkg update " << e.first;
            behind++;
        } else {
            std::cout << "  up to date";
        }
        if (!newer.empty()) {
            std::cout << "  (newer version " << newer << ": nexapkg add " << le.source.substr(0, le.source.rfind('@'))
                      << "@" << newer << ")";
            behind++;
        }
        std::cout << "\n";
    }
    if (checked == 0) std::cout << "[nexapkg] No git dependencies are locked (run nexapkg install)\n";
    return 0;
}

// clean: the installed packages and the build records; --cache the git cache too.
static int cmdClean(const std::string& dir, bool cache) {
    fs::path base = dir.empty() ? fs::current_path() : fs::path(dir);
    int removed = 0;
    for (const fs::path& p : {base / ".nexa" / "packages", base / ".nexa" / "build"}) {
        std::error_code ec;
        if (fs::exists(p, ec)) { removeTree(p); removed++; std::cout << "[nexapkg] Removed " << p.string() << "\n"; }
    }
    if (cache) {
        const fs::path c = fs::path(getHome()) / ".nexa" / "cache" / "git";
        std::error_code ec;
        if (fs::exists(c, ec)) { removeTree(c); removed++; std::cout << "[nexapkg] Removed " << c.string() << "\n"; }
    }
    if (removed == 0) std::cout << "[nexapkg] Nothing to clean\n";
    return 0;
}

// ----------------------------------------------------------------------------
// Targets: platforms installed for NexaC --target
// ----------------------------------------------------------------------------
//
// A target package is a directory holding target.json and the source it names,
// and it is installed whole into ~/.nexa/targets/<name>/. They come out of one
// repository with a directory per platform, and a sparse checkout fetches only
// the one being installed -- so a repository that grows more platforms does not
// make installing any one of them slower.

static const char* kDefaultTargetRepo = "Bobism-2009/Nexa-Targets";

static fs::path getTargetsDir() {
    return fs::path(getHome()) / ".nexa" / "targets";
}

static fs::path getTargetCacheDir(const std::string& name) {
    return fs::path(getHome()) / ".nexa" / "cache" / "targets" / name;
}

static const char* quiet() {
#ifdef _WIN32
    return " >NUL 2>NUL";
#else
    return " >/dev/null 2>/dev/null";
#endif
}

static std::string readTargetField(const fs::path& dir, const std::string& key) {
    std::ifstream in(dir / "target.json", std::ios::binary);
    if (!in) return std::string();
    std::stringstream ss;
    ss << in.rdbuf();
    return findStringField(ss.str(), key);
}

// Replaces whatever is installed under this name with src. The compiled
// runtime in the cache goes too: it was built from the sources being replaced.
static bool placeTarget(const fs::path& src, const std::string& name) {
    std::error_code ec;
    fs::path dest = getTargetsDir() / name;
    removeTree(dest);
    removeTree(getTargetCacheDir(name));
    fs::create_directories(dest.parent_path(), ec);
    fs::copy(src, dest, fs::copy_options::recursive | fs::copy_options::overwrite_existing, ec);
    if (ec || !fs::exists(dest / "target.json")) {
        std::cerr << "[nexapkg] Could not install into " << dest.string()
                  << (ec ? (": " + ec.message()) : std::string()) << "\n";
        return false;
    }
    std::string ver = readTargetField(dest, "version");
    std::string desc = readTargetField(dest, "description");
    std::cout << "[nexapkg] Installed target " << name << (ver.empty() ? "" : (" " + ver)) << "\n";
    if (!desc.empty()) std::cout << "[nexapkg]   " << desc << "\n";
    std::cout << "[nexapkg]   Build with: NexaC file.nxa --target " << name << "\n";
    std::cout << "[nexapkg]   The first build compiles the target's runtime from source, once.\n";
    return true;
}

static int cmdTargetInstall(const std::string& name, const std::string& from, bool force) {
    if (name.empty() || name.find_first_of("/\\.") != std::string::npos) {
        std::cerr << "[nexapkg] target install: '" << name << "' is not a target name\n";
        return 1;
    }
    if (fs::exists(getTargetsDir() / name / "target.json") && !force) {
        std::cout << "[nexapkg] Target " << name << " is already installed (use 'nexapkg target update "
                  << name << "' or --force)\n";
        return 0;
    }

    // A directory on disk: for working on a package before it is published.
    // Either the target's own directory, or a repository holding it.
    if (!from.empty() && fs::is_directory(from)) {
        fs::path base = fs::absolute(from);
        fs::path src = fs::exists(base / "target.json") ? base : base / name;
        if (!fs::exists(src / "target.json")) {
            std::cerr << "[nexapkg] No target.json in " << src.string() << "\n";
            return 1;
        }
        return placeTarget(src, name) ? 0 : 1;
    }

    std::string repo = from.empty() ? kDefaultTargetRepo : from;
    std::string url, ref;
    splitSourceRef(repo, url, ref);
    if (url.find("http") != 0) url = "https://github.com/" + url;
    if (!gitAvailable()) {
        std::cerr << "[nexapkg] git not found; cannot fetch targets from " << url << "\n";
        return 1;
    }

    fs::path tmp = fs::temp_directory_path() / ("nexapkg_target_" + name);
    std::error_code ec;
    removeTree(tmp);
    std::string branch = ref.empty() ? "" : (" --branch \"" + ref + "\"");
    std::cout << "[nexapkg] Fetching target " << name << " from " << url << (ref.empty() ? "" : ("@" + ref)) << "...\n";
    // Only this target's directory is checked out. git older than 2.25 has no
    // sparse checkout, and gets the whole repository instead.
    bool sparse = std::system(("git clone --depth 1 --filter=blob:none --sparse" + branch + " \"" + url +
                               "\" \"" + tmp.string() + "\"" + quiet()).c_str()) == 0;
    if (sparse) {
        sparse = std::system(("git -C \"" + tmp.string() + "\" sparse-checkout set \"" + name + "\"" +
                              quiet()).c_str()) == 0;
    }
    if (!sparse) {
        removeTree(tmp);
        if (std::system(("git clone --depth 1" + branch + " \"" + url + "\" \"" + tmp.string() + "\"" +
                         quiet()).c_str()) != 0) {
            std::cerr << "[nexapkg] Failed to fetch " << url << "\n";
            return 1;
        }
    }

    fs::path src = tmp / name;
    if (!fs::exists(src / "target.json")) {
        std::cerr << "[nexapkg] " << url << " has no target named '" << name << "'\n";
        // The tree is known even where its files were not checked out.
        std::string all = runCapture("git -C \"" + tmp.string() + "\" ls-tree --name-only HEAD");
        std::stringstream ls(all);
        std::string line, avail;
        while (std::getline(ls, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (runCapture("git -C \"" + tmp.string() + "\" ls-tree --name-only HEAD \"" + line + "/target.json\"").empty()) continue;
            avail += " " + line;
        }
        if (!avail.empty()) std::cerr << "[nexapkg] Available:" << avail << "\n";
        removeTree(tmp);
        return 1;
    }
    bool ok = placeTarget(src, name);
    removeTree(tmp);
    return ok ? 0 : 1;
}

static int cmdTargetList() {
    std::error_code ec;
    std::vector<std::string> names;
    if (fs::exists(getTargetsDir(), ec)) {
        for (const auto& e : fs::directory_iterator(getTargetsDir(), ec)) {
            if (e.is_directory() && fs::exists(e.path() / "target.json")) names.push_back(e.path().filename().string());
        }
    }
    if (names.empty()) {
        std::cout << "[nexapkg] No targets installed. Windows, Linux, macOS and --wasm are built in;\n"
                     "[nexapkg] others install with: nexapkg target install <name>   (e.g. arm64-linux)\n";
        return 0;
    }
    std::sort(names.begin(), names.end());
    for (const std::string& n : names) {
        fs::path d = getTargetsDir() / n;
        std::string ver = readTargetField(d, "version");
        std::string desc = readTargetField(d, "description");
        bool built = fs::exists(getTargetCacheDir(n), ec);
        std::cout << "  " << n << (ver.empty() ? "" : ("  " + ver)) << (built ? "" : "  (runtime not built yet)") << "\n";
        if (!desc.empty()) std::cout << "      " << desc << "\n";
    }
    return 0;
}

static int cmdTargetRemove(const std::string& name) {
    std::error_code ec;
    fs::path d = getTargetsDir() / name;
    if (name.empty() || !fs::exists(d / "target.json")) {
        std::cerr << "[nexapkg] No target named '" << name << "' is installed\n";
        return 1;
    }
    removeTree(d);
    removeTree(getTargetCacheDir(name));
    std::cout << "[nexapkg] Removed target " << name << " and its compiled runtime\n";
    return 0;
}

static int cmdTarget(const std::vector<std::string>& pos, bool force, const std::string& from) {
    if (pos.empty() || pos[0] == "list" || pos[0] == "ls") return cmdTargetList();
    const std::string& sub = pos[0];
    std::string name = pos.size() >= 2 ? pos[1] : "";
    if (sub == "install" || sub == "add") return cmdTargetInstall(name, from, force);
    if (sub == "update") return cmdTargetInstall(name, from, true);
    if (sub == "remove" || sub == "rm" || sub == "uninstall") return cmdTargetRemove(name);
    std::cerr << "[nexapkg] Unknown target command: " << sub << " (install, update, list, remove)\n";
    return 1;
}

// ----------------------------------------------------------------------------
// Argument dispatch
// ----------------------------------------------------------------------------
static void printHelp() {
    std::cout <<
        "nexapkg - Nexa package manager\n"
        "\n"
        "Usage:\n"
        "  nexapkg init [dir]                 Create nexapkg.json (name = folder)\n"
        "  nexapkg add <spec> [dir]           Add a dependency and install it\n"
        "  nexapkg add <spec> as <path> [dir] Add under a custom include path\n"
        "  nexapkg remove <name> [dir]        Remove a dependency (alias: rm, uninstall)\n"
        "  nexapkg install [--global] [--force] [dir]\n"
        "                                     Install all manifest dependencies\n"
        "  nexapkg install <spec> [dir]       Add then install a single dependency\n"
        "  nexapkg update [name] [dir]        Re-fetch git dependencies, refresh lock\n"
        "  nexapkg list [dir]                 Dependencies, what they brought in, lock state\n"
        "  nexapkg outdated [dir]             Locked packages with newer commits or versions\n"
        "  nexapkg clean [--cache] [dir]      Remove packages and build records (--cache: git cache)\n"
        "\n"
        "A package's own nexapkg.json dependencies are installed with it. NexaC build\n"
        "installs what is missing first, at the commits nexapkg.lock names.\n"
        "\n"
        "Targets (platforms for NexaC --target; Windows, Linux, macOS and --wasm are built in):\n"
        "  nexapkg target install <name>      Install one, e.g. arm64-linux\n"
        "  nexapkg target update <name>       Re-fetch it (its runtime is rebuilt on next use)\n"
        "  nexapkg target list                Show installed targets\n"
        "  nexapkg target remove <name>       Remove it and its compiled runtime\n"
        "    --from <owner/repo | ./dir>      Somewhere other than Bobism-2009/Nexa-Targets\n"
        "\n"
        "Specs:\n"
        "  owner/repo            GitHub repo (default branch)\n"
        "  owner/repo@v1.2.0     pin to a tag or branch\n"
        "  https://host/x.git    full git URL (optionally @ref)\n"
        "  ./path or /abs/path   local file or directory (kept relative to the project)\n"
        "\n"
        "Use an installed package:  #include <name/module>\n";
}

// Collect positionals (non-flag args) and flags.
struct Args {
    std::vector<std::string> pos;
    bool global = false;
    bool force = false;
    bool cache = false;  // nexapkg clean --cache
    std::string from;  // nexapkg target install --from <repo | dir>
};

static Args parseArgs(int argc, char* argv[], int start) {
    Args a;
    for (int i = start; i < argc; i++) {
        std::string s = argv[i];
        if (s == "--global") a.global = true;
        else if (s == "--force" || s == "-f") a.force = true;
        else if (s == "--cache") a.cache = true;
        else if (s == "--from" && i + 1 < argc) a.from = argv[++i];
        else a.pos.push_back(s);
    }
    return a;
}

// A spec references a package (owner/repo, URL, ./local, name@ref); anything else is a dir.
static bool looksLikeSpec(const std::string& s) {
    if (s == "." || s == "..") return false;
    return s.find('/') != std::string::npos || s.find('\\') != std::string::npos || s.rfind("http", 0) == 0 ||
           s.rfind("file:", 0) == 0 || s.find('@') != std::string::npos;
}

static int run(int argc, char* argv[]) {
    if (argc < 2) { printHelp(); return 0; }
    std::string cmd = argv[1];
    if (cmd == "--help" || cmd == "-h" || cmd == "help") { printHelp(); return 0; }

    Args a = parseArgs(argc, argv, 2);

    if (cmd == "init") {
        return cmdInit(a.pos.empty() ? "" : a.pos[0]);
    }
    if (cmd == "add") {
        if (a.pos.empty()) { std::cerr << "[nexapkg] add: missing <spec>\n"; return 1; }
        // forms: add <spec> [dir]   |   add as <path> <spec> [dir]   |   add <spec> as <path> [dir]
        if (a.pos.size() >= 3 && a.pos[1] == "as") {
            return cmdAdd(a.pos[0], a.pos.size() >= 4 ? a.pos[3] : "", a.pos[2]);
        }
        if (a.pos[0] == "as") {
            if (a.pos.size() < 3) { std::cerr << "[nexapkg] add as <path> <spec>\n"; return 1; }
            std::string asPath = a.pos[1], spec = a.pos[2];
            std::string dir = a.pos.size() >= 4 ? a.pos[3] : "";
            return cmdAdd(spec, dir, asPath);
        }
        std::string spec = a.pos[0];
        std::string dir = a.pos.size() >= 2 ? a.pos[1] : "";
        return cmdAdd(spec, dir, "");
    }
    if (cmd == "remove" || cmd == "rm" || cmd == "uninstall") {
        if (a.pos.empty()) { std::cerr << "[nexapkg] remove: missing <name>\n"; return 1; }
        std::string name = a.pos[0];
        std::string dir = a.pos.size() >= 2 ? a.pos[1] : "";
        return cmdRemove(name, dir);
    }
    if (cmd == "install") {
        // Optional single spec to add-then-install, plus optional dir.
        std::string spec, dir;
        for (const std::string& p : a.pos) {
            if (looksLikeSpec(p)) { if (spec.empty()) spec = p; }
            else if (dir.empty()) dir = p;
        }
        if (!spec.empty()) {
            if (a.global) {
                // Install a single spec directly into the global store (no manifest).
                fs::path projBase = dir.empty() ? fs::current_path() : fs::path(dir);
                ResolvedSpec r = resolveSpec(spec, projBase);
                std::string commit;
                bool ok = installDep(r.includePath, r.source, fs::path(getPackagesDir()), projBase,
                                     "", a.force, commit);
                return ok ? 0 : 1;
            }
            // Auto-create a manifest so 'install <spec>' works in a fresh project.
            fs::path base = dir.empty() ? fs::current_path() : fs::path(dir);
            if (!fs::exists(base / "nexapkg.json")) cmdInit(dir);
            if (cmdAdd(spec, dir, "") != 0) return 1;
        }
        return installAll(dir, a.global, a.force, false, "");
    }
    if (cmd == "update") {
        std::string name, dir;
        for (const std::string& p : a.pos) {
            if (p == "." || p == ".." || p.find('/') != std::string::npos) { if (dir.empty()) dir = p; }
            else if (name.empty()) name = p;
        }
        return installAll(dir, a.global, true, true, name);
    }
    if (cmd == "target" || cmd == "targets") {
        return cmdTarget(a.pos, a.force, a.from);
    }
    if (cmd == "list" || cmd == "ls") {
        return cmdList(a.pos.empty() ? "" : a.pos[0]);
    }
    if (cmd == "outdated") {
        return cmdOutdated(a.pos.empty() ? "" : a.pos[0]);
    }
    if (cmd == "clean") {
        return cmdClean(a.pos.empty() ? "" : a.pos[0], a.cache);
    }
    std::cerr << "[nexapkg] Unknown command: " << cmd << "\n";
    printHelp();
    return 1;
}

}  // namespace pkg
}  // namespace nexa
