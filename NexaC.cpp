#include "include/Lexer.hpp"
#include "include/Parser.hpp"
#include "include/Transpiler.hpp"
#include "include/Modules.hpp"
#include "include/nexapkg.hpp"
#include "include/NexaUpgrade.hpp"
#include "include/Help.hpp"
#include "include/Target.hpp"

#include <iostream>
#include <fstream>
#include <sstream>
#include <cstdlib>
#include <cctype>
#include <string>
#include <cstdio>
#include <filesystem>
#include <vector>

#ifdef __APPLE__
#include <mach-o/dyld.h>
#endif

#ifdef _WIN32
#include <windows.h>
#else
#include <unistd.h>
#include <sys/wait.h>
#endif

#define NEXAC_VERSION "0.1.18"

static std::string getExePath() {
#ifdef __linux__
    char buf[4096];
    ssize_t n = readlink("/proc/self/exe", buf, sizeof(buf) - 1);
    if (n > 0) { buf[n] = 0; return std::string(buf); }
#elif defined(_WIN32)
    char buf[4096];
    if (GetModuleFileNameA(NULL, buf, sizeof(buf))) return std::string(buf);
#elif defined(__APPLE__)
    char buf[4096];
    uint32_t sz = sizeof(buf);
    if (_NSGetExecutablePath(buf, &sz) == 0) return std::string(buf);
#endif
    return "";
}

// ---------------------------------------------------------------------------
// "NexaC build" skips a step nothing has changed for.
//
// Each build it starts is told, by NEXA_BUILD_DEPS, where to write what went
// into it: the file it made ("out") and every file it read ("in") -- the .nxa
// and its includes, packages, C++ headers, --link inputs, shaders, the target's
// spec. "NexaC build" keeps that list, with each file's time and size, in
// .nexa/build/ beside the manifest. Next time the step is skipped only if the
// output is still there and every input, the command, the NexaC binary and the
// environment that steers the compiler are all as they were. Anything it cannot
// account for -- a missing or unreadable record -- is a rebuild, never a skip.
// ---------------------------------------------------------------------------
static void nexaWriteBuildDeps(const std::string& output, const std::set<std::string>& sources,
                               const std::vector<std::string>& extra) {
    const char* to = std::getenv("NEXA_BUILD_DEPS");
    if (!to || !*to) return;
    namespace fs = std::filesystem;
    std::error_code ec;
    FILE* f = std::fopen(to, "wb");
    if (!f) return;
    std::fprintf(f, "out %s\n", fs::absolute(output, ec).string().c_str());
    for (const std::string& s : sources) std::fprintf(f, "in %s\n", s.c_str());
    for (const std::string& s : extra) std::fprintf(f, "in %s\n", fs::absolute(s, ec).string().c_str());
    std::fclose(f);
}

// time and size of a file, or "-" for one that is not there.
static std::string nexaFileStamp(const std::filesystem::path& p) {
    namespace fs = std::filesystem;
    std::error_code ec;
    if (!fs::is_regular_file(p, ec)) return "-";
    const auto t = fs::last_write_time(p, ec);
    if (ec) return "?";
    const auto size = fs::file_size(p, ec);
    if (ec) return "?";
    return std::to_string((long long)t.time_since_epoch().count()) + ":" + std::to_string((unsigned long long)size);
}

// Everything besides the files that decides what a step makes: its command,
// this NexaC, the environment variables the compiler reads, and the
// manifest's build settings.
static std::string nexaBuildKey(const std::string& args, const std::string& settings) {
    std::string key = args + "|nexac=" + nexaFileStamp(getExePath()) + "|" + settings;
    static const char* const kEnv[] = {"NEXA_CXX", "NEXA_CXXFLAGS", "NEXA_LDFLAGS", "NEXA_NO_PCH", "NEXA_NO_SLIM",
                                       "NEXA_NO_SLIM_ENTRY", "NEXA_TARGET_CLANG", "NEXA_WASM_CXX", "SOURCE_DATE_EPOCH",
                                       "VULKAN_SDK", "WASI_SDK_PATH", "WASI_SYSROOT", "EMSDK", nullptr};
    for (int i = 0; kEnv[i]; i++) {
        if (const char* v = std::getenv(kEnv[i])) key += std::string("|") + kEnv[i] + "=" + v;
    }
    for (char& c : key) if (c == '\n' || c == '\r') c = ' ';
    return key;
}

static std::string nexaBuildRecordName(const std::string& args) {
    unsigned long long h = 1469598103934665603ULL;
    for (unsigned char c : args) { h ^= c; h *= 1099511628211ULL; }
    char buf[24];
    std::snprintf(buf, sizeof buf, "%016llx", h);
    return std::string(buf) + ".stamp";
}

// Whether the record says the step is done and nothing it used has changed.
static bool nexaBuildIsCurrent(const std::filesystem::path& record, const std::string& key) {
    std::ifstream in(record, std::ios::binary);
    if (!in) return false;
    std::string line;
    if (!std::getline(in, line) || line != "nexa-build 1") return false;
    if (!std::getline(in, line) || line != "key " + key) return false;
    bool sawOut = false;
    while (std::getline(in, line)) {
        if (line.rfind("out ", 0) == 0) {
            if (nexaFileStamp(line.substr(4)) == "-") return false;
            sawOut = true;
            continue;
        }
        // in <stamp> <path>
        if (line.rfind("in ", 0) != 0) return false;
        const size_t sp = line.find(' ', 3);
        if (sp == std::string::npos) return false;
        const std::string was = line.substr(3, sp - 3);
        if (was == "?" || nexaFileStamp(line.substr(sp + 1)) != was) return false;
    }
    return sawOut;
}

// Turns what the build wrote into the record of it, with each input's stamp.
static void nexaBuildRecord(const std::filesystem::path& deps, const std::filesystem::path& record,
                            const std::string& key) {
    std::ifstream in(deps, std::ios::binary);
    if (!in) return;
    std::string out = "nexa-build 1\nkey " + key + "\n";
    std::string line;
    bool sawOut = false;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.rfind("out ", 0) == 0) {
            out += line + "\n";
            sawOut = true;
        } else if (line.rfind("in ", 0) == 0) {
            out += "in " + nexaFileStamp(line.substr(3)) + " " + line.substr(3) + "\n";
        }
    }
    in.close();
    if (!sawOut) return;
    std::ofstream o(record, std::ios::binary);
    o << out;
}

static void nexaSetEnv(const char* name, const std::string& value) {
#ifdef _WIN32
    _putenv_s(name, value.c_str());
#else
    if (value.empty()) unsetenv(name);
    else setenv(name, value.c_str(), 1);
#endif
}

// Scan dir for .nxa file containing fn main() or fn __init__(). Prefer main, then main.nxa.
static std::string findEntryFile(const std::filesystem::path& base) {
    namespace fs = std::filesystem;
    std::string foundMain, foundInit;
    for (const auto& e : fs::directory_iterator(base)) {
        if (!e.is_regular_file()) continue;
        std::string name = e.path().filename().string();
        if (name.size() < 5 || name.substr(name.size() - 4) != ".nxa") continue;
        std::ifstream f(e.path());
        if (!f) continue;
        std::string content((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
        f.close();
        bool hasMain = content.find("fn main(") != std::string::npos;
        bool hasInit = content.find("fn __init__(") != std::string::npos;
        if (hasMain) {
            if (name == "main.nxa") return (base / name).string();
            if (foundMain.empty()) foundMain = (base / name).string();
        }
        if (hasInit && foundInit.empty()) foundInit = (base / name).string();
    }
    return !foundMain.empty() ? foundMain : foundInit;
}

static int runNexaCChild(const std::string& extraArgs) {
    std::string exePath = getExePath();
#ifdef _WIN32
    if (exePath.empty()) exePath = "NexaC.exe";
    std::string cmdLine = "\"" + exePath + "\" " + extraArgs;
    std::vector<char> mutableCmd(cmdLine.begin(), cmdLine.end());
    mutableCmd.push_back('\0');
    STARTUPINFOA si{};
    PROCESS_INFORMATION pi{};
    si.cb = sizeof(si);
    BOOL ok = CreateProcessA(
        NULL,
        mutableCmd.data(),
        NULL,
        NULL,
        FALSE,
        0,
        NULL,
        NULL,
        &si,
        &pi
    );
    if (!ok) {
        std::cerr << "[Nexa] Error: Failed to launch build command.\n";
        return 1;
    }
    WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD exitCode = 1;
    GetExitCodeProcess(pi.hProcess, &exitCode);
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);
    return (exitCode == 0) ? 0 : 1;
#else
    std::string cmd = exePath.empty() ? "NexaC" : ("\"" + exePath + "\"");
    cmd += " " + extraArgs;
    int ret = std::system(cmd.c_str());
    return (ret == 0) ? 0 : 1;
#endif
}

static int doBuild(const std::string& dir) {
    namespace fs = std::filesystem;
    fs::path base = dir.empty() ? fs::current_path() : fs::path(dir);
    std::error_code dirEc;
    if (!fs::is_directory(base, dirEc)) {
        std::cerr << "[Nexa] Error: " << dir << " is not a directory (NexaC build [dir])\n";
        return 1;
    }
    nexa::pkg::Manifest manifest;
    fs::path manifestPath = base / "nexapkg.json";
    if (fs::exists(manifestPath)) {
        nexa::pkg::readManifest(manifestPath, manifest);
    }
    // The packages first: what is missing is installed, at the commits
    // nexapkg.lock names, and a local package picks up its latest edits.
    if (!manifest.deps.empty()) {
        if (nexa::pkg::installAll(base.string(), false, false, false, "", true) != 0) {
            std::cerr << "[Nexa] Error: the project's packages could not be installed\n";
            return 1;
        }
    }

    // One build of the program, a library or a target: skipped when its record
    // in .nexa/build says nothing it is made from has changed.
    const fs::path records = base / ".nexa" / "build";
    std::string settings = "x11=" + manifest.x11 + "\nlibc=" + manifest.libc;
    // Asset folders: a file added or taken away has no stamp to change, so the
    // list of them is part of the key. Only the browser builds embed them, but
    // a key that is a little too careful costs one extra build, not a stale one.
    if (!manifest.assets.empty()) {
        std::error_code aec;
        settings += "\nassets=";
        for (const std::string& a : manifest.assets) {
            const fs::path p = base / a;
            settings += a + ";";
            if (fs::is_directory(p, aec)) {
                std::vector<std::string> names;
                for (fs::recursive_directory_iterator it(p, aec), end; !aec && it != end; it.increment(aec)) {
                    if (it->is_regular_file(aec)) names.push_back(it->path().lexically_relative(base).generic_string());
                }
                std::sort(names.begin(), names.end());
                for (const std::string& n : names) settings += n + ";";
            }
        }
    }
    auto step = [&](const std::string& args, const std::string& label) -> int {
        const std::string key = nexaBuildKey(args, settings);
        const fs::path record = records / nexaBuildRecordName(args);
        if (nexaBuildIsCurrent(record, key)) {
            std::cout << "[Nexa] " << label << " is up to date\n" << std::flush;
            return 0;
        }
        std::error_code ec;
        fs::remove(record, ec);
        fs::create_directories(records, ec);
        const fs::path deps = record.string() + ".deps";
        fs::remove(deps, ec);
        nexaSetEnv("NEXA_BUILD_DEPS", ec ? std::string() : deps.string());
        const int ret = runNexaCChild(args);
        nexaSetEnv("NEXA_BUILD_DEPS", "");
        if (ret == 0) nexaBuildRecord(deps, record, key);
        fs::remove(deps, ec);
        return ret;
    };

    std::string entry;
    if (!manifest.entry.empty()) {
        fs::path entryPath = base / manifest.entry;
        if (!fs::exists(entryPath)) {
            std::cerr << "[Nexa] Error: Entry file not found: " << entryPath.string() << "\n";
            return 1;
        }
        entry = entryPath.string();
    } else {
        entry = findEntryFile(base);
    }
    if (entry.empty()) {
        std::cerr << "[Nexa] Error: No .nxa file with fn main() or fn __init__() in " << base.string() << "\n";
        std::cerr << "Run 'NexaC init' to create a project.\n";
        return 1;
    }
    fs::path entryPath(entry);
    std::string outBase;
    if (!manifest.output.empty()) {
        fs::path outPath(manifest.output);
        outBase = outPath.is_absolute() ? outPath.string() : (base / outPath).string();
    } else {
        outBase = (base / entryPath.stem()).string();
    }
    // "dll", "staticLib" and "object": every entry is checked before anything
    // is built, so a typo in a list fails at once instead of after a long build.
    enum LibKind { Shared, Static, Object };
    struct Lib { fs::path src; std::string out; LibKind kind; };
    std::vector<Lib> libs;
    {
        bool bad = false;
        for (const std::string& p : manifest.dllProblems) {
            std::cerr << "[Nexa] Error: nexapkg.json: " << p << "\n";
            bad = true;
        }
        auto add = [&](const std::vector<nexa::pkg::DllSpec>& list, LibKind kind) {
            const char* what = kind == Shared ? "DLL" : kind == Static ? "Static library" : "Object";
            for (const nexa::pkg::DllSpec& d : list) {
                fs::path src = base / d.source;
                if (!fs::exists(src)) {
                    std::cerr << "[Nexa] Error: " << what << " source not found: " << src.string() << "\n";
                    bad = true;
                    continue;
                }
                std::string out;
                if (!d.output.empty()) {
                    fs::path p(d.output);
                    out = p.is_absolute() ? p.string() : (base / p).string();
                } else {
                    out = (base / src.stem()).string();
                }
                // Two of a kind written to one name: the second would replace the first.
                const std::string key = fs::absolute(out).lexically_normal().string();
                for (const Lib& l : libs) {
                    if (l.kind == kind && fs::absolute(l.out).lexically_normal().string() == key) {
                        std::cerr << "[Nexa] Error: nexapkg.json: " << l.src.filename().string() << " and "
                                  << src.filename().string() << " would both be built as " << fs::path(out).filename().string()
                                  << "; name one of them with { \"source\": \"...\", \"output\": \"...\" }\n";
                        bad = true;
                    }
                }
                libs.push_back({src, out, kind});
            }
        };
        add(manifest.dlls, Shared);
        add(manifest.staticLibs, Static);
        add(manifest.objects, Object);
        if (bad) return 1;
    }
    auto libLabel = [](const Lib& l, const std::string& out) {
        return std::string(l.kind == Shared ? "The library " : l.kind == Static ? "The static library " : "The object ") +
               fs::path(out).filename().string();
    };

    int exeRet = step("\"" + entry + "\" -o \"" + outBase + "\"", fs::path(outBase).filename().string());
    if (exeRet != 0) return exeRet;

    // Like "targets": a library that fails does not stop the others, and the
    // build still ends non-zero.
    int libFailed = 0;
    for (const Lib& l : libs) {
#ifdef _WIN32
        const char* sharedFlag = "--dll";
#else
        const char* sharedFlag = "--shared";
#endif
        // --preserve-names so dll.call(h, "SaveSettings") uses the Nexa function name.
        const std::string flag = l.kind == Shared ? std::string(sharedFlag) + " --preserve-names"
                               : l.kind == Static ? "--static-lib" : "--object";
        if (step("\"" + l.src.string() + "\" " + flag + " -o \"" + l.out + "\"", libLabel(l, l.out)) != 0) {
            if (libs.size() > 1) std::cerr << "[Nexa] Error: " << libLabel(l, l.out) << " failed\n";
            libFailed++;
        }
    }
    if (libFailed > 0) {
        if (libs.size() > 1) std::cerr << "[Nexa] " << libFailed << " of " << libs.size() << " libraries failed\n";
        return 1;
    }

    // "targets" in nexapkg.json: the other platforms this project ships, built
    // by the same "NexaC build" that built the host's. Each one is the existing
    // --target / --win / --wasm path, driven from the manifest rather than from
    // a line someone has to remember to type -- so what a project ships is
    // written down once, next to its name. The program, and then every library
    // and object, as for the host.
    //
    // Outputs are suffixed with the target, so they sit beside the host build
    // instead of overwriting it.
    //
    // A build that fails does not stop the others: a multi-platform build is
    // worth more when it tells you about all of them at once rather than
    // stopping at the first. The exit code is still a failure if any did.
    int crossFailed = 0, crossBuilds = 0;
    auto crossStep = [&](const std::string& args, const std::string& label, const std::string& announce) {
        crossBuilds++;
        if (nexaBuildIsCurrent(records / nexaBuildRecordName(args), nexaBuildKey(args, settings))) {
            std::cout << "[Nexa] " << label << " is up to date\n" << std::flush;
            return;
        }
        // Flushed: the child writes straight to the console, so without this
        // the announcements all arrive after the builds they announce.
        std::cout << "[Nexa] " << announce << "\n" << std::flush;
        if (step(args, label) != 0) {
            std::cerr << "[Nexa] Error: " << label << " failed\n";
            crossFailed++;
        }
    };
    for (const std::string& t : manifest.targets) {
        std::string low;
        for (char c : t) low += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        if (low == "host" || low == "native" || low == "linux" || low == "macos" || low == "darwin") {
            std::cerr << "[Nexa] Note: \"" << t << "\" in targets is the build that already "
                         "happens; drop it from the list\n";
            continue;
        }
        const bool web = low == "wasm" || low == "web" || low == "browser";
        const bool win = low == "windows" || low == "win";
        const std::string flag = web ? "--wasm" : win ? "--win" : "--target \"" + t + "\"";
        const std::string outFor = outBase + "-" + low;
        crossStep("\"" + entry + "\" " + flag + " -o \"" + outFor + "\"", "The " + t + " build", "Also building for " + t);

        int skippedShared = 0, skippedWeb = 0;
        for (const Lib& l : libs) {
            if (web) { skippedWeb++; continue; }
            std::string libFlag;
            if (l.kind == Shared) {
                // A Windows DLL is what --dll makes, on Windows and from Linux alike.
                if (!win) { skippedShared++; continue; }
                libFlag = "--dll --preserve-names";
            } else {
                libFlag = flag + (l.kind == Static ? " --static-lib" : " --object");
            }
            const std::string out = l.out + "-" + low;
            crossStep("\"" + l.src.string() + "\" " + libFlag + " -o \"" + out + "\"",
                      libLabel(l, out) + " for " + t, "Also building " + libLabel(l, out).substr(4) + " for " + t);
        }
        if (skippedShared > 0) {
            std::cerr << "[Nexa] Note: " << skippedShared << " shared librar" << (skippedShared == 1 ? "y" : "ies")
                      << " in \"dll\" not built for " << t << ": a shared library for an installed platform "
                         "is not supported yet (its \"staticLib\" and \"object\" entries are built)\n";
        }
        if (skippedWeb > 0) {
            std::cerr << "[Nexa] Note: the " << t << " build is the program only: a browser build has no "
                         "library or object form\n";
        }
    }
    if (crossFailed > 0) {
        std::cerr << "[Nexa] " << crossFailed << " of " << crossBuilds << " build(s) for other targets failed\n";
        return 1;
    }
    return 0;
}

static int doInit(const std::string& dir) {
    namespace fs = std::filesystem;
    fs::path base = dir.empty() ? fs::current_path() : fs::path(dir);
    std::error_code ec;
    if (fs::exists(base / "nexapkg.json", ec)) {
        // The directory is somebody's work: never write over it.
        std::cerr << "[Nexa] Error: " << (dir.empty() ? std::string("this directory") : "'" + dir + "'")
                  << " is already a Nexa project (nexapkg.json exists).\n";
        return 1;
    }
    if (!dir.empty()) {
        // A folder that has files already (sources, a README) is made a project
        // around them; what is there is kept.
        fs::create_directories(base, ec);
        if (ec) {
            std::cerr << "[Nexa] Error: cannot create '" << dir << "': " << ec.message() << "\n";
            return 1;
        }
    }
    std::string mainNxa = R"(#include <std/io>

fn main() {
    io.println("Hello, Nexa!");
}
)";
    std::string gitignore = R"(# Build output
*.exe
*.o
*.cpp
*.so
*.dll

# Packages
.nexa/

# Temp
*.tmp
)";
    fs::path absBase = fs::absolute(base, ec).lexically_normal();
    if (absBase.filename().empty()) absBase = absBase.parent_path();  // "." and "dir/" name the folder itself
    std::string projName = absBase.filename().string();
    if (projName.empty()) projName = "myapp";
    std::string jsonName;
    for (char c : projName) {
        if (c == '"' || c == '\\') jsonName += '\\';
        jsonName += c;
    }
    // A program already here is the project's entry: no second main.nxa beside it.
    std::string entry;
    for (const char* c : {"main.nxa", "src/main.nxa", "app.nxa", "src/app.nxa"}) {
        if (fs::exists(base / c, ec)) { entry = c; break; }
    }
    std::string nexapkgJson = "{\n  \"name\": \"" + jsonName + "\",\n" +
        (entry.empty() || entry == "main.nxa" ? std::string() : "  \"entry\": \"" + entry + "\",\n") +
        "  \"dependencies\": {}\n}\n";
    // A file that is already there is the user's, and is kept as it is.
    struct Scaffold { const char* name; const std::string* text; const char* what; };
    const Scaffold files[] = {
        {"main.nxa", &mainNxa, "Entry point"},
        {"nexapkg.json", &nexapkgJson, "Package manifest (nexapkg add, install)"},
        {".gitignore", &gitignore, "Ignore build artifacts"},
    };
    bool kept[3] = {false, false, false};
    for (int i = 0; i < 3; i++) {
        const fs::path p = base / files[i].name;
        if (fs::exists(p, ec) || (i == 0 && !entry.empty())) { kept[i] = true; continue; }
        std::ofstream out(p);
        out << *files[i].text;
        out.close();
        if (!out) {
            std::cerr << "[Nexa] Error: cannot write " << p.string() << "\n";
            return 1;
        }
    }
    std::cout << "[Nexa] Initialized project in " << base.string() << "\n";
    for (int i = 0; i < 3; i++) {
        std::string label = i == 0 && !entry.empty() ? entry : files[i].name;
        label.resize(12, ' ');
        std::cout << "  " << label << " - " << (kept[i] ? "kept (already here)" : files[i].what) << "\n";
    }
    std::cout << "Run: NexaC build  |  nexapkg add <pkg> && nexapkg install\n";
    return 0;
}

static void nexaPrependProcessPath(const std::string& dir);
#ifdef _WIN32
static void nexaRefreshWindowsCompilerPath();
#endif
static bool nexaHasPython();

// An MSVC-targeted clang (the official LLVM Windows build) cannot drive Nexa's
// MinGW-shaped flags or the file/gfx helpers. Skip it so a machine with both
// LLVM and MinGW still builds the way MinGW alone does.
static bool nexaWindowsCxxIsMsvcClang(const char* cxx) {
#ifdef _WIN32
    std::string name = cxx ? cxx : "";
    if (name.find("clang") == std::string::npos) return false;
    std::string cmd = "\"";
    cmd += cxx;
    cmd += "\" -dumpmachine 2>nul";
    FILE* f = _popen(cmd.c_str(), "r");
    if (!f) return false;
    char buf[128] = {};
    if (!fgets(buf, sizeof(buf), f)) {
        _pclose(f);
        return false;
    }
    _pclose(f);
    return std::strstr(buf, "msvc") != nullptr;
#else
    (void)cxx;
    return false;
#endif
}

// Status lines used to print whatever `where` returned, which on Windows is a
// full path (often the Store shim). Keep the spawn path correct, but label the
// tool the way earlier releases did: "clang++", "g++", …
static std::string nexaCxxDisplayName(const std::string& cxx) {
    if (cxx.empty()) return cxx;
    std::string base = cxx;
    size_t slash = base.find_last_of("/\\");
    if (slash != std::string::npos) base = base.substr(slash + 1);
#ifdef _WIN32
    if (base.size() > 4) {
        std::string low = base;
        for (char& c : low) c = (char)std::tolower((unsigned char)c);
        if (low.size() >= 4 && low.compare(low.size() - 4, 4, ".exe") == 0) base.resize(base.size() - 4);
        else if (low.size() >= 4 && low.compare(low.size() - 4, 4, ".cmd") == 0) base.resize(base.size() - 4);
        else if (low.size() >= 4 && low.compare(low.size() - 4, 4, ".bat") == 0) base.resize(base.size() - 4);
    }
#endif
    return base;
}

// On Windows native: find clang, g++, or gcc (MinGW/MSYS2). Returns compiler name or empty.
static std::string findWindowsCxxNative() {
#ifdef _WIN32
    // NEXA_CXX names the compiler outright, as it already did on Unix. Without
    // it the search below always prefers clang, so a machine with both could
    // not be made to build the way a machine with only MinGW does -- which is
    // the configuration the GNU linker flags are for.
    if (const char* env = std::getenv("NEXA_CXX")) {
        if (*env) return env;
    }
    nexaRefreshWindowsCompilerPath();
    // `where` lists every match; take the first non-MSVC clang so a machine with
    // both the official LLVM build and llvm-mingw still gets the gnu one. Put
    // that directory first on PATH and return the bare name — same status line
    // as before the absolute path leaked into "Compiling with …".
    {
        FILE* w = _popen("where clang++ 2>nul", "r");
        if (w) {
            char line[1024];
            while (fgets(line, sizeof(line), w)) {
                size_t n = std::strlen(line);
                while (n > 0 && (line[n - 1] == '\n' || line[n - 1] == '\r')) line[--n] = 0;
                if (n == 0) continue;
                if (nexaWindowsCxxIsMsvcClang(line)) continue;
                _pclose(w);
                std::error_code ec;
                std::filesystem::path p(line);
                nexaPrependProcessPath(p.parent_path().string());
                return "clang++";
            }
            _pclose(w);
        }
    }
    const char* candidates[] = {"clang", "g++", "gcc"};
    for (const char* cxx : candidates) {
        std::string cmd = "where ";
        cmd += cxx;
        cmd += " >nul 2>&1";
        if (std::system(cmd.c_str()) != 0) continue;
        if (nexaWindowsCxxIsMsvcClang(cxx)) continue;
        return cxx;
    }
    return "";
#else
    return "";
#endif
}

// On Linux/macOS: pick the native C++ compiler. NEXA_CXX overrides (a name on PATH or a
// full path); otherwise prefer clang++, then g++ (same order as the Makefile). Returns
// compiler name or empty.
static std::string findUnixCxxNative() {
#ifdef _WIN32
    return "";
#else
    if (const char* env = std::getenv("NEXA_CXX")) {
        if (*env) return env;
    }
    const char* candidates[] = {"clang++", "g++"};
    for (const char* cxx : candidates) {
        std::string cmd = "command -v ";
        cmd += cxx;
        cmd += " >/dev/null 2>&1";
        if (std::system(cmd.c_str()) == 0)
            return cxx;
    }
    return "";
#endif
}

// Return mingw-g++ path for Windows cross-compile (skip clang). Used as fallback when clang fails.
static std::string findMingwCxx() {
#ifdef _WIN32
    return "";
#else
    FILE* f = popen("which x86_64-w64-mingw32-g++ 2>/dev/null", "r");
    if (f) {
        char buf[256];
        if (fgets(buf, sizeof(buf), f) && buf[0]) {
            std::string s(buf);
            while (!s.empty() && (s.back() == '\n' || s.back() == '\r')) s.pop_back();
            pclose(f);
            return s;
        }
        pclose(f);
    }
    f = popen("which i686-w64-mingw32-g++ 2>/dev/null", "r");
    if (f) {
        char buf[256];
        if (fgets(buf, sizeof(buf), f) && buf[0]) {
            std::string s(buf);
            while (!s.empty() && (s.back() == '\n' || s.back() == '\r')) s.pop_back();
            pclose(f);
            return s;
        }
        pclose(f);
    }
    return "";
#endif
}

#ifndef _WIN32
static bool nexaProgramOnPath(const std::string& name) {
    return std::system(("command -v " + name + " >/dev/null 2>&1").c_str()) == 0;
}
#endif

// Return C++ compiler for cross-compiling to Windows (clang with mingw target, or mingw-g++ fallback).
static std::string findWindowsCxx() {
#ifdef _WIN32
    return "";  // On Windows, use clang++ for DLL
#else
    // Prefer clang++ with mingw target
    FILE* f = popen("which clang++ 2>/dev/null", "r");
    if (f) {
        char buf[256];
        if (fgets(buf, sizeof(buf), f) && buf[0]) {
            std::string s(buf);
            while (!s.empty() && (s.back() == '\n' || s.back() == '\r')) s.pop_back();
            pclose(f);
            return s;
        }
        pclose(f);
    }
    f = popen("which x86_64-w64-mingw32-g++ 2>/dev/null", "r");
    if (f) {
        char buf[256];
        if (fgets(buf, sizeof(buf), f) && buf[0]) {
            std::string s(buf);
            while (!s.empty() && (s.back() == '\n' || s.back() == '\r')) s.pop_back();
            pclose(f);
            return s;
        }
        pclose(f);
    }
    f = popen("which i686-w64-mingw32-g++ 2>/dev/null", "r");
    if (f) {
        char buf[256];
        if (fgets(buf, sizeof(buf), f) && buf[0]) {
            std::string s(buf);
            while (!s.empty() && (s.back() == '\n' || s.back() == '\r')) s.pop_back();
            pclose(f);
            return s;
        }
        pclose(f);
    }
    return "";
#endif
}

enum class WasmKind { None, Emscripten, Wasi };

struct WasmTool {
    std::string cxx;
    WasmKind kind = WasmKind::None;
    std::string sysroot;
};

static bool nexaCmdExists(const std::string& name) {
#ifdef _WIN32
    return std::system(("where " + name + " >nul 2>&1").c_str()) == 0;
#else
    return std::system(("command -v " + name + " >/dev/null 2>&1").c_str()) == 0;
#endif
}

static bool nexaPathExists(const std::string& p) {
    return !p.empty() && std::filesystem::exists(p);
}

static std::string nexaPopenAll(const std::string& cmd) {
#ifdef _WIN32
    FILE* f = _popen(cmd.c_str(), "r");
#else
    FILE* f = popen(cmd.c_str(), "r");
#endif
    if (!f) return "";
    std::string s;
    char buf[512];
    while (fgets(buf, sizeof(buf), f)) s += buf;
#ifdef _WIN32
    _pclose(f);
#else
    pclose(f);
#endif
    return s;
}

static void nexaPrependProcessPath(const std::string& dir) {
    if (dir.empty() || !nexaPathExists(dir)) return;
    const char* cur = std::getenv("PATH");
    std::string path = cur ? cur : "";
#ifdef _WIN32
    const char sep = ';';
#else
    const char sep = ':';
#endif
    std::string token = dir;
    if (path.find(token) != std::string::npos) return;
    std::string next = token + sep + path;
#ifdef _WIN32
    SetEnvironmentVariableA("PATH", next.c_str());
    _putenv_s("PATH", next.c_str());
#else
    setenv("PATH", next.c_str(), 1);
#endif
}

#ifdef _WIN32
static void nexaAddDirIfExe(const std::filesystem::path& dir, const char* exe) {
    std::error_code ec;
    if (std::filesystem::exists(dir / exe, ec)) {
        nexaPrependProcessPath(dir.string());
    }
}

static void nexaScanForExe(const std::filesystem::path& root, const char* exe, int depth) {
    std::error_code ec;
    if (depth < 0 || !std::filesystem::exists(root, ec) || !std::filesystem::is_directory(root, ec)) return;
    nexaAddDirIfExe(root, exe);
    if (depth == 0) return;
    for (std::filesystem::directory_iterator it(root, ec), end; it != end && !ec; it.increment(ec)) {
        if (it->is_directory(ec)) nexaScanForExe(it->path(), exe, depth - 1);
    }
}

// Like nexaScanForExe, but it says where. Needed where "is it on PATH" is not
// a question that can be asked: `where` is itself a program, and a build run
// with a stripped PATH cannot find it. Returns the directory holding the exe,
// or empty, and prepends it to this process's PATH so a bare name runs.
static std::string nexaFindExeUnder(const std::filesystem::path& root, const char* exe, int depth) {
    std::error_code ec;
    if (depth < 0 || !std::filesystem::exists(root, ec) || !std::filesystem::is_directory(root, ec)) {
        return "";
    }
    if (std::filesystem::exists(root / exe, ec)) {
        std::string dir = root.string();
        nexaPrependProcessPath(dir);
        return dir;
    }
    if (depth == 0) return "";
    for (std::filesystem::directory_iterator it(root, ec), end; it != end && !ec; it.increment(ec)) {
        if (!it->is_directory(ec)) continue;
        std::string hit = nexaFindExeUnder(it->path(), exe, depth - 1);
        if (!hit.empty()) return hit;
    }
    return "";
}

// Pick up winget/LLVM/MinGW locations that `where` misses (legacy C:\mingw64 vs WinGet Packages).
// Cheap on the common path: WinGet Links + known dirs. Recurse Packages only if still missing.
// llvm-mingw (gnu) must win over the official LLVM Windows build (msvc): slim
// binaries and the file/gfx helpers are shaped for the MinGW runtime.
static void nexaRefreshWindowsCompilerPath() {
    const char* la = std::getenv("LOCALAPPDATA");
    const char* pf = std::getenv("ProgramFiles");
    const char* pfx = std::getenv("ProgramFiles(x86)");
    if (la && la[0]) {
        std::filesystem::path local(la);
        nexaPrependProcessPath((local / "Microsoft" / "WinGet" / "Links").string());
        nexaAddDirIfExe(local / "Programs" / "LLVM" / "bin", "clang++.exe");
        nexaAddDirIfExe(local / "Programs" / "WinLibs" / "mingw64" / "bin", "g++.exe");
    }
    if (pf && pf[0]) {
        nexaAddDirIfExe(std::filesystem::path(pf) / "LLVM" / "bin", "clang++.exe");
    }
    if (pfx && pfx[0]) {
        nexaAddDirIfExe(std::filesystem::path(pfx) / "LLVM" / "bin", "clang++.exe");
    }
    nexaAddDirIfExe("C:\\mingw64\\bin", "g++.exe");
    nexaAddDirIfExe("C:\\WinLibs\\mingw64\\bin", "g++.exe");
    nexaAddDirIfExe("C:\\tools\\winlibs\\mingw64\\bin", "g++.exe");
    nexaAddDirIfExe("C:\\msys64\\ucrt64\\bin", "g++.exe");
    nexaAddDirIfExe("C:\\msys64\\mingw64\\bin", "g++.exe");
    if (la && la[0]) {
        std::filesystem::path pkgs = std::filesystem::path(la) / "Microsoft" / "WinGet" / "Packages";
        // Always look for llvm-mingw's clang even when g++ is already on PATH:
        // findWindowsCxxNative prefers a non-msvc clang, and this is where it lives.
        // Skip dirs whose path does not say mingw -- those are MSVC-targeted builds.
        std::error_code ec;
        if (std::filesystem::exists(pkgs, ec)) {
            for (std::filesystem::directory_iterator it(pkgs, ec), end; it != end && !ec; it.increment(ec)) {
                if (!it->is_directory(ec)) continue;
                const std::string pkg = it->path().string();
                std::string lower = pkg;
                for (char& c : lower) c = (char)std::tolower((unsigned char)c);
                if (lower.find("mingw") == std::string::npos) continue;
                std::string gnu = nexaFindExeUnder(it->path(), "clang++.exe", 4);
                if (!gnu.empty()) {
                    nexaPrependProcessPath(gnu);
                    break;
                }
            }
        }
        if (!nexaCmdExists("g++") && !nexaCmdExists("clang++") && !nexaCmdExists("g++.exe")) {
            nexaScanForExe(pkgs, "g++.exe", 5);
            if (!nexaCmdExists("g++") && !nexaCmdExists("g++.exe")) nexaScanForExe(pkgs, "clang++.exe", 5);
        }
    }
}

static void nexaRefreshWindowsToolPath() {
    nexaRefreshWindowsCompilerPath();
    const char* la = std::getenv("LOCALAPPDATA");
    const char* pf = std::getenv("ProgramFiles");
    if (la && la[0]) {
        std::filesystem::path local(la);
        nexaAddDirIfExe(local / "Programs" / "Git" / "cmd", "git.exe");
        nexaAddDirIfExe(local / "Programs" / "Python" / "Python312", "python.exe");
        nexaAddDirIfExe(local / "Programs" / "Python" / "Python313", "python.exe");
        nexaAddDirIfExe(local / "Programs" / "Python" / "Python314", "python.exe");
        nexaAddDirIfExe(local / "Programs" / "Python" / "Launcher", "py.exe");
        nexaScanForExe(local / "Programs" / "Python", "python.exe", 2);
        nexaAddDirIfExe(local / "Programs" / "nodejs", "node.exe");
    }
    if (pf && pf[0]) {
        std::filesystem::path prog(pf);
        nexaAddDirIfExe(prog / "Git" / "cmd", "git.exe");
        nexaAddDirIfExe(prog / "nodejs", "node.exe");
        nexaScanForExe(prog / "Python312", "python.exe", 1);
        nexaScanForExe(prog / "Python313", "python.exe", 1);
    }
    if (la && la[0]) {
        std::filesystem::path pkgs = std::filesystem::path(la) / "Microsoft" / "WinGet" / "Packages";
        if (!nexaCmdExists("git")) nexaScanForExe(pkgs, "git.exe", 5);
        if (!nexaHasPython()) nexaScanForExe(pkgs, "python.exe", 5);
        if (!nexaCmdExists("node")) nexaScanForExe(pkgs, "node.exe", 5);
    }
}

static bool nexaWingetHasId(const std::string& id) {
    if (!nexaCmdExists("winget")) return false;
    std::string out = nexaPopenAll("winget list -e --id " + id + " --disable-interactivity 2>nul");
    if (out.find("No installed package found") != std::string::npos) return false;
    return out.find(id) != std::string::npos;
}

// Install only if the package is not already present. Never upgrades.
static bool nexaWingetInstallMissing(const std::string& id) {
    if (nexaWingetHasId(id)) return true;
    if (!nexaCmdExists("winget")) return false;
    std::cout << "[Nexa] Installing " << id << " (missing; will not upgrade existing tools)...\n";
    std::cout.flush();
    std::string cmd = "winget install --id " + id +
        " -e --accept-package-agreements --accept-source-agreements --disable-interactivity --no-upgrade --scope user";
    if (std::system(cmd.c_str()) == 0) {
        nexaRefreshWindowsToolPath();
        return true;
    }
    cmd = "winget install --id " + id +
        " -e --accept-package-agreements --accept-source-agreements --disable-interactivity --no-upgrade";
    int rc = std::system(cmd.c_str());
    nexaRefreshWindowsToolPath();
    return rc == 0;
}
#endif

// `where python` hits the Windows Store stub and is not a real interpreter.
static bool nexaHasPython() {
#ifdef _WIN32
    if (std::system("python -c \"import sys\" >nul 2>&1") == 0) return true;
    if (std::system("py -3 -c \"import sys\" >nul 2>&1") == 0) return true;
    if (std::system("python3 -c \"import sys\" >nul 2>&1") == 0) return true;
    return false;
#else
    return std::system("python3 -c \"import sys\" >/dev/null 2>&1") == 0
        || std::system("python -c \"import sys\" >/dev/null 2>&1") == 0;
#endif
}

// When the user asked NexaC to fetch a toolchain, install missing host tools.
// Skip anything already on PATH or already registered with winget.
static bool nexaEnsureHostTool(const std::string& cmd, const char* wingetId, const char* aptPkg) {
#ifdef _WIN32
    nexaRefreshWindowsToolPath();
#endif
    if (cmd == "python" || cmd == "python3") {
        if (nexaHasPython()) return true;
    } else if (nexaCmdExists(cmd)) {
        return true;
    }
#ifdef _WIN32
    if (wingetId && wingetId[0]) {
        if (!nexaWingetInstallMissing(wingetId)) return false;
        nexaRefreshWindowsToolPath();
        if (cmd == "python" || cmd == "python3") return nexaHasPython();
        return nexaCmdExists(cmd);
    }
    return false;
#else
    (void)wingetId;
    if (!aptPkg || !aptPkg[0]) return false;
#if defined(__APPLE__)
    if (nexaCmdExists("brew")) {
        std::cout << "[Nexa] Installing " << aptPkg << " with Homebrew...\n";
        std::cout.flush();
        return std::system((std::string("brew list ") + aptPkg + " >/dev/null 2>&1 || brew install " + aptPkg).c_str()) == 0
            && nexaCmdExists(cmd);
    }
    return false;
#else
    if (nexaCmdExists("apt-get")) {
        std::cout << "[Nexa] Installing " << aptPkg << "...\n";
        std::cout.flush();
        return std::system((std::string("sudo apt-get install -y --no-upgrade ") + aptPkg).c_str()) == 0
            && nexaCmdExists(cmd);
    }
    if (nexaCmdExists("dnf")) {
        std::string check = std::string("rpm -q ") + aptPkg + " >/dev/null 2>&1";
        if (std::system(check.c_str()) == 0) return nexaCmdExists(cmd);
        return std::system((std::string("sudo dnf install -y ") + aptPkg).c_str()) == 0
            && nexaCmdExists(cmd);
    }
    return false;
#endif
#endif
}

// Build settings from the project's nexapkg.json. They live in the manifest
// rather than behind command-line flags, so how a project is built travels
// with the project instead of with the line someone typed. NexaC reads the
// manifest itself, which is why "NexaC build" needs no new argument to pass
// one down to the compile it spawns.
//
// "x11": what a Linux std/gfx or std/ui executable speaks X11 with -- "embed"
// (the default) is NexaC's own client compiled in, "system" the shared libX11.
// Empty is unset. Read on every platform, so a typo is an error on the machine
// the author is sitting at rather than only on Linux.
static std::string nexaProjectX11;
static std::string nexaProjectLibc;  // nexapkg.json "libc": "glibc" (default) or "musl"
static std::string nexaProjectRelro;  // nexapkg.json "relro": true (default) or false, as written
// "assets": files and folders a browser build carries inside it, as written in
// the manifest (relative to it), and the directory the manifest is in.
static std::vector<std::string> nexaProjectAssets;
static std::string nexaProjectDir;

// The manifest covering a source file: nexapkg.json in its directory, or in
// the nearest parent that has one. A file built outside any project finds
// none and keeps the defaults.
static void nexaLoadProjectSettings(const std::string& sourceFile) {
    namespace fs = std::filesystem;
    std::error_code ec;
    fs::path dir = fs::absolute(fs::path(sourceFile), ec).parent_path();
    for (int up = 0; up < 24 && !dir.empty(); up++) {
        fs::path candidate = dir / "nexapkg.json";
        if (fs::exists(candidate, ec)) {
            nexa::pkg::Manifest m;
            if (nexa::pkg::readManifest(candidate, m)) {
                nexaProjectX11 = m.x11;
                nexaProjectLibc = m.libc;
                nexaProjectRelro = m.relro;
                nexaProjectAssets = m.assets;
                nexaProjectDir = dir.string();
            }
            return;
        }
        fs::path parent = dir.parent_path();
        if (parent == dir) break;
        dir = parent;
    }
}

// Said plainly and early, because the alternative is a link that silently did
// something other than what the project asked for.
static bool nexaCheckProjectSettings() {
    namespace fs = std::filesystem;
    for (const std::string& a : nexaProjectAssets) {
        // An asset is found in the page at the path it has in the project, so it
        // has to have one: inside the project, written relative to the manifest.
        const fs::path p(a);
        bool up = false;
        for (const fs::path& part : p) if (part == "..") up = true;
        if (p.is_absolute() || p.has_root_name() || up) {
            std::cerr << "[Nexa] Error: nexapkg.json \"assets\" has \"" << a
                      << "\"; an asset is a path inside the project, relative to nexapkg.json "
                         "(the program reads it by that path)\n";
            return false;
        }
        std::error_code ec;
        if (!fs::exists(fs::path(nexaProjectDir) / p, ec)) {
            std::cerr << "[Nexa] Error: nexapkg.json \"assets\" has \"" << a
                      << "\", which is not there (looked in " << nexaProjectDir << ")\n";
            return false;
        }
    }
    if (!nexaProjectRelro.empty() && nexaProjectRelro != "true" && nexaProjectRelro != "false") {
        std::cerr << "[Nexa] Error: nexapkg.json \"relro\" is " << nexaProjectRelro
                  << "; it takes true (the default) or false (no RELRO: a smaller Linux program)\n";
        return false;
    }
    if (!nexaProjectLibc.empty() && nexaProjectLibc != "glibc" && nexaProjectLibc != "musl") {
        std::cerr << "[Nexa] Error: nexapkg.json \"libc\" is \"" << nexaProjectLibc
                  << "\"; it takes \"glibc\" (the system's, the default) or \"musl\" (built into the program)\n";
        return false;
    }
    if (nexaProjectX11.empty() || nexaProjectX11 == "embed" || nexaProjectX11 == "system") return true;
    std::cerr << "[Nexa] Error: nexapkg.json \"x11\" is \"" << nexaProjectX11
              << "\"; it takes \"embed\" (NexaC's own X11 client, the default) or "
                 "\"system\" (the shared libX11)\n";
    return false;
}

// Every file the assets name, a folder walked, as absolute paths: what a
// browser build is made from beside its sources, so changing one rebuilds it.
static std::vector<std::string> nexaAssetFiles() {
    namespace fs = std::filesystem;
    std::vector<std::string> out;
    std::error_code ec;
    for (const std::string& a : nexaProjectAssets) {
        const fs::path p = fs::path(nexaProjectDir) / a;
        if (fs::is_directory(p, ec)) {
            for (fs::recursive_directory_iterator it(p, ec), end; !ec && it != end; it.increment(ec)) {
                if (it->is_regular_file(ec)) out.push_back(it->path().string());
            }
        } else {
            out.push_back(p.string());
        }
    }
    return out;
}

// Emscripten's --embed-file for each asset, mounted at its path in the project.
// The page's working directory is /, so the relative path the program uses on
// disk names the same file there. A folder is embedded with everything in it.
// '@' separates the file from where it goes, so one in a name is doubled.
static std::string nexaAssetEmbedFlags() {
    namespace fs = std::filesystem;
    auto at = [](std::string s) {
        std::string o;
        for (char c : s) { o += c; if (c == '@') o += '@'; }
        return o;
    };
    std::string flags;
    for (const std::string& a : nexaProjectAssets) {
        const std::string src = (fs::path(nexaProjectDir) / a).lexically_normal().generic_string();
        std::string dst = fs::path(a).lexically_normal().generic_string();
        while (!dst.empty() && dst.back() == '/') dst.pop_back();
        if (dst.empty() || dst == ".") dst = "";
        flags += " --embed-file \"" + at(src) + "@/" + at(dst) + "\"";
    }
    return flags;
}

// Whether every --link input is a COFF object of resources alone -- what windres makes
// of a .rc (an icon, a version block): sections named .rsrc and nothing else. Such an
// object has no code, so it needs nothing from the C runtime's startup, and the slim
// entry point can take it. Anything else, or a file that cannot be read, is not.
static bool nexaLinkInputsAreResourcesOnly(const std::vector<std::string>& inputs) {
    for (const std::string& path : inputs) {
        std::ifstream f(path, std::ios::binary);
        unsigned char h[20];
        if (!f.read(reinterpret_cast<char*>(h), sizeof h)) return false;
        const unsigned machine = h[0] | (h[1] << 8);
        const unsigned sections = h[2] | (h[3] << 8);
        const unsigned optional = h[16] | (h[17] << 8);
        if (machine != 0x8664 && machine != 0x14c && machine != 0xaa64 && machine != 0x1c4) return false;
        if (optional != 0 || sections == 0 || sections > 16) return false;
        for (unsigned s = 0; s < sections; s++) {
            char sh[40];
            if (!f.read(sh, sizeof sh)) return false;
            if (std::string(sh, 5) != ".rsrc") return false;
        }
    }
    return true;
}


static WasmTool findWasmCxx() {
    WasmTool w;
    if (const char* env = std::getenv("NEXA_WASM_CXX")) {
        if (env[0]) {
            w.cxx = env;
            std::string low = env;
            for (char& c : low) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            w.kind = (low.find("em++") != std::string::npos || low.find("emcc") != std::string::npos)
                ? WasmKind::Emscripten : WasmKind::Wasi;
            if (const char* sr = std::getenv("WASI_SYSROOT")) w.sysroot = sr;
            else if (const char* wp = std::getenv("WASI_SDK_PATH")) {
#ifdef _WIN32
                w.sysroot = std::string(wp) + "\\share\\wasi-sysroot";
#else
                w.sysroot = std::string(wp) + "/share/wasi-sysroot";
#endif
            }
            return w;
        }
    }

    auto takeEm = [&](const std::string& p, bool onPath) -> bool {
        if (p.empty()) return false;
        if (onPath) {
            if (!nexaCmdExists(p)) return false;
        } else if (!nexaPathExists(p)) {
            return false;
        }
        w.cxx = p;
        w.kind = WasmKind::Emscripten;
        return true;
    };

    if (takeEm("em++", true)) return w;
#ifdef _WIN32
    if (takeEm("em++.exe", true)) return w;
    if (takeEm("em++.bat", true)) return w;
#endif

    auto takeEmAt = [&](const std::string& dir) -> bool {
        if (dir.empty()) return false;
#ifdef _WIN32
        if (takeEm(dir + "\\em++.exe", false)) return true;
        if (takeEm(dir + "\\em++.bat", false)) return true;
        if (takeEm(dir + "\\em++", false)) return true;
#else
        if (takeEm(dir + "/em++", false)) return true;
#endif
        return false;
    };

    if (const char* emsdk = std::getenv("EMSDK")) {
        if (emsdk[0]) {
#ifdef _WIN32
            if (takeEmAt(std::string(emsdk) + "\\upstream\\emscripten")) return w;
#else
            if (takeEmAt(std::string(emsdk) + "/upstream/emscripten")) return w;
#endif
        }
    }

    auto takeEmHome = [&](const char* home) -> bool {
        if (!home || !home[0]) return false;
#ifdef _WIN32
        return takeEmAt(std::string(home) + "\\emsdk\\upstream\\emscripten");
#else
        return takeEmAt(std::string(home) + "/emsdk/upstream/emscripten");
#endif
    };
    if (takeEmHome(std::getenv("USERPROFILE"))) return w;
    if (takeEmHome(std::getenv("HOME"))) return w;

    if (const char* wasi = std::getenv("WASI_SDK_PATH")) {
        if (wasi[0]) {
#ifdef _WIN32
            std::string cxx = std::string(wasi) + "\\bin\\clang++.exe";
            if (!nexaPathExists(cxx)) cxx = std::string(wasi) + "\\bin\\clang++";
            std::string root = std::string(wasi) + "\\share\\wasi-sysroot";
#else
            std::string cxx = std::string(wasi) + "/bin/clang++";
            std::string root = std::string(wasi) + "/share/wasi-sysroot";
#endif
            if (nexaPathExists(cxx)) {
                w.cxx = cxx;
                w.kind = WasmKind::Wasi;
                if (nexaPathExists(root)) w.sysroot = root;
                return w;
            }
        }
    }
    return w;
}

static std::string nexaUserHome() {
#ifdef _WIN32
    const char* p = std::getenv("USERPROFILE");
    if (!p || !p[0]) p = std::getenv("HOME");
#else
    const char* p = std::getenv("HOME");
    if (!p || !p[0]) p = std::getenv("USERPROFILE");
#endif
    return (p && p[0]) ? std::string(p) : std::string();
}

static std::string nexaDefaultEmsdkDir() {
    std::string home = nexaUserHome();
    if (home.empty()) return "";
#ifdef _WIN32
    return (std::filesystem::path(home) / "emsdk").string();
#else
    return (std::filesystem::path(home) / "emsdk").string();
#endif
}

// Yes/No install prompt. Windows uses a real MessageBox; macOS/Linux use the native dialog.
static bool nexaStdinIsTerminal();

static bool nexaAskYesNo(const char* title, const char* text) {
#ifdef _WIN32
    // No keyboard on standard input, no question. A modal put up where nobody
    // can click it does not ask anything -- it stops the build until somebody
    // notices, which is how a test suite, a CI step or a build launched from
    // an editor ends up hanging. The caller says what is missing and carries
    // on instead. Being wrong in this direction costs a prompt; being wrong in
    // the other costs the build.
    if (!nexaStdinIsTerminal()) return false;
    using MsgBoxFn = int (WINAPI*)(HWND, LPCSTR, LPCSTR, UINT);
    HMODULE user32 = LoadLibraryA("user32.dll");
    if (!user32) return false;
    auto fn = reinterpret_cast<MsgBoxFn>(GetProcAddress(user32, "MessageBoxA"));
    int r = 0;
    if (fn) {
        r = fn(NULL, text, title, MB_YESNO | MB_ICONQUESTION | MB_SETFOREGROUND | MB_TOPMOST);
    }
    FreeLibrary(user32);
    return r == IDYES;
#elif defined(__APPLE__)
    std::string script = "display dialog \"";
    for (const char* p = text; *p; ++p) {
        if (*p == '"') script += '\\';
        if (*p == '\n') script += "\\n";
        else script += *p;
    }
    script += "\" with title \"";
    script += title;
    script += "\" buttons {\"Cancel\", \"Install\"} default button \"Install\" with icon caution";
    std::string cmd = "osascript -e '";
    cmd += script;
    cmd += "' >/dev/null 2>&1";
    return std::system(cmd.c_str()) == 0;
#else
    auto shEscape = [](const char* s) {
        std::string o = "'";
        for (const char* p = s; *p; ++p) {
            if (*p == '\'') o += "'\\''";
            else o += *p;
        }
        o += "'";
        return o;
    };
    if (nexaCmdExists("zenity")) {
        std::string cmd = "zenity --question --title=";
        cmd += shEscape(title);
        cmd += " --text=";
        cmd += shEscape(text);
        cmd += " --ok-label=Install --cancel-label=Cancel >/dev/null 2>&1";
        return std::system(cmd.c_str()) == 0;
    }
    if (nexaCmdExists("kdialog")) {
        std::string cmd = "kdialog --title ";
        cmd += shEscape(title);
        cmd += " --yesno ";
        cmd += shEscape(text);
        cmd += " >/dev/null 2>&1";
        return std::system(cmd.c_str()) == 0;
    }
    if (isatty(STDIN_FILENO)) {
        std::cerr << title << "\n" << text << " [Y/n] ";
        std::cerr.flush();
        std::string line;
        if (!std::getline(std::cin, line)) return false;
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
        if (line.empty() || line == "y" || line == "Y" || line == "yes" || line == "Yes") return true;
        return false;
    }
    return false;
#endif
}

// Is someone watching? A modal box is only worth showing to a person; in a
// build script or a test run it would take the focus and wait for a click that
// is never coming.
static bool nexaStdinIsTerminal() {
#ifdef _WIN32
    // Not _isatty. On Windows that answers "is this a character device", and
    // NUL is one: a build run with < NUL or < /dev/null -- which is how a
    // script says there is nobody here -- comes back as a terminal. Asking the
    // console directly is the question that was meant. A handle that is a file,
    // a pipe, NUL, or missing altogether all answer no.
    const HANDLE h = GetStdHandle(STD_INPUT_HANDLE);
    if (h == NULL || h == INVALID_HANDLE_VALUE) return false;
    DWORD mode = 0;
    return GetConsoleMode(h, &mode) != 0;
#else
    return isatty(STDIN_FILENO) != 0;
#endif
}

static void nexaAlert(const char* title, const char* text) {
#ifdef _WIN32
    using MsgBoxFn = int (WINAPI*)(HWND, LPCSTR, LPCSTR, UINT);
    HMODULE user32 = LoadLibraryA("user32.dll");
    if (user32) {
        auto fn = reinterpret_cast<MsgBoxFn>(GetProcAddress(user32, "MessageBoxA"));
        if (fn) fn(NULL, text, title, MB_OK | MB_ICONWARNING | MB_SETFOREGROUND | MB_TOPMOST);
        FreeLibrary(user32);
    }
#elif defined(__APPLE__)
    std::string script = "display dialog \"";
    for (const char* p = text; *p; ++p) {
        if (*p == '"') script += '\\';
        if (*p == '\n') script += "\\n";
        else script += *p;
    }
    script += "\" with title \"";
    script += title;
    script += "\" buttons {\"OK\"} default button \"OK\" with icon caution";
    std::string cmd = "osascript -e '";
    cmd += script;
    cmd += "' >/dev/null 2>&1";
    std::system(cmd.c_str());
#else
    if (nexaCmdExists("zenity")) {
        std::string cmd = "zenity --warning --title='NexaC' --text='";
        cmd += text;
        cmd += "' >/dev/null 2>&1";
        std::system(cmd.c_str());
    } else if (nexaCmdExists("kdialog")) {
        std::string cmd = "kdialog --error '";
        cmd += text;
        cmd += "' >/dev/null 2>&1";
        std::system(cmd.c_str());
    }
#endif
    std::cerr << "[Nexa] " << title << ": " << text << "\n";
}

static void nexaPrintWasmInstallHelp() {
    std::cerr << "[Nexa] Error: No WebAssembly C++ toolchain found.\n";
    std::cerr << "  Install Emscripten (em++) and put it on PATH, or set EMSDK:\n";
    std::cerr << "    https://emscripten.org/docs/getting_started/downloads.html\n";
    std::cerr << "  Or install WASI-SDK and set WASI_SDK_PATH.\n";
    std::cerr << "  Override the compiler with NEXA_WASM_CXX.\n";
}

static bool nexaEmsdkHasToolchain(const std::string& dest) {
    std::filesystem::path em = std::filesystem::path(dest) / "upstream" / "emscripten";
#ifdef _WIN32
    return nexaPathExists((em / "em++.bat").string()) || nexaPathExists((em / "em++.exe").string())
        || nexaPathExists((em / "em++").string());
#else
    return nexaPathExists((em / "em++").string());
#endif
}

static void nexaPrependEmsdkRuntime(const std::string& dest) {
    if (dest.empty() || !nexaPathExists(dest)) return;
#ifdef _WIN32
    SetEnvironmentVariableA("EMSDK", dest.c_str());
    _putenv_s("EMSDK", dest.c_str());
#else
    setenv("EMSDK", dest.c_str(), 1);
#endif
    std::filesystem::path root(dest);
    nexaPrependProcessPath((root / "upstream" / "emscripten").string());
    std::error_code ec;
    std::filesystem::path nodeRoot = root / "node";
    if (std::filesystem::exists(nodeRoot, ec) && std::filesystem::is_directory(nodeRoot, ec)) {
        for (std::filesystem::directory_iterator it(nodeRoot, ec), end; it != end && !ec; it.increment(ec)) {
            if (!it->is_directory(ec)) continue;
#ifdef _WIN32
            nexaAddDirIfExe(it->path(), "node.exe");
            nexaAddDirIfExe(it->path() / "bin", "node.exe");
#else
            nexaPrependProcessPath((it->path() / "bin").string());
#endif
        }
    }
}

static bool nexaInstallEmsdk(const std::string& dest) {
    if (dest.empty()) {
        nexaAlert("NexaC", "Cannot install Emscripten: no user home directory.");
        return false;
    }
#ifdef _WIN32
    nexaRefreshWindowsToolPath();
#endif

#ifdef _WIN32
    const std::string launcher = (std::filesystem::path(dest) / "emsdk.bat").string();
#else
    const std::string launcher = (std::filesystem::path(dest) / "emsdk").string();
#endif

    // Already have a working SDK in ~/emsdk — reuse it (do not pull "latest").
    if (nexaEmsdkHasToolchain(dest)) {
        std::cout << "[Nexa] Using existing Emscripten in " << dest << " (not upgrading).\n";
        std::cout.flush();
        nexaPrependEmsdkRuntime(dest);
        return true;
    }

    if (!nexaEnsureHostTool("git", "Git.Git", "git")) {
        nexaAlert("NexaC",
            "Git is required to install the WASM toolchain, and NexaC could not install it.\n"
            "Install Git, then retry --wasm.");
        return false;
    }
    if (!nexaEnsureHostTool("python", "Python.Python.3.12", "python3") &&
        !nexaHasPython()) {
        nexaAlert("NexaC",
            "Python is required by emsdk, and NexaC could not install it.\n"
            "Install Python 3, then retry --wasm.");
        return false;
    }

    if (!nexaPathExists(launcher)) {
        if (nexaPathExists(dest)) {
            std::error_code ec;
            if (!std::filesystem::is_empty(dest, ec)) {
                nexaAlert("NexaC",
                    ("Cannot install Emscripten: " + dest +
                     " already exists and is not an emsdk checkout.").c_str());
                return false;
            }
        }
        std::cout << "[Nexa] Cloning emsdk into " << dest << "...\n";
        std::cout.flush();
        std::string clone = "git clone --depth 1 https://github.com/emscripten-core/emsdk.git \"" + dest + "\"";
        if (std::system(clone.c_str()) != 0) {
            nexaAlert("NexaC", "Failed to clone emsdk. Check your network and Git install.");
            return false;
        }
    }

    if (nexaEmsdkHasToolchain(dest)) {
        nexaPrependEmsdkRuntime(dest);
        return true;
    }

    std::cout << "[Nexa] Installing Emscripten (first-time download; later --wasm reuses this)...\n";
    std::cout.flush();
    std::string install = "\"" + launcher + "\" install latest";
    std::string activate = "\"" + launcher + "\" activate latest";
    if (std::system(install.c_str()) != 0) {
        nexaAlert("NexaC", "emsdk install failed. See the console output for details.");
        return false;
    }
    if (std::system(activate.c_str()) != 0) {
        nexaAlert("NexaC", "emsdk activate failed. See the console output for details.");
        return false;
    }
    nexaPrependEmsdkRuntime(dest);
    return true;
}

static bool nexaEnsureWasmTool(WasmTool& tool) {
#ifdef _WIN32
    nexaRefreshWindowsToolPath();
#endif
    {
        const std::string dest = nexaDefaultEmsdkDir();
        if (!dest.empty()) nexaPrependEmsdkRuntime(dest);
    }
    tool = findWasmCxx();
    if (tool.kind != WasmKind::None) {
        nexaPrependEmsdkRuntime(nexaDefaultEmsdkDir());
        return true;
    }

    const std::string dest = nexaDefaultEmsdkDir();
    std::string ask =
        "NexaC needs the Emscripten WASM toolchain (em++) to compile --wasm.\n\n"
        "Install it now? Missing Git/Python will be installed too.\n"
        "An existing emsdk checkout is reused (not upgraded).\n\n  ";
    ask += dest.empty() ? std::string("(your home folder)/emsdk") : dest;

    std::cout << "[Nexa] WASM toolchain not found.\n";
    std::cout.flush();
    if (!nexaAskYesNo("NexaC - Install WASM toolchain?", ask.c_str())) {
        nexaPrintWasmInstallHelp();
        return false;
    }
    if (!nexaInstallEmsdk(dest)) return false;

    nexaPrependEmsdkRuntime(dest);
    tool = findWasmCxx();
    if (tool.kind == WasmKind::None) {
        nexaAlert("NexaC",
            "Emscripten finished installing, but em++ was still not found.\n"
            "Open a new terminal, or set EMSDK to your emsdk folder, and retry --wasm.");
        nexaPrintWasmInstallHelp();
        return false;
    }
    std::cout << "[Nexa] WASM toolchain ready: " << tool.cxx << "\n";
    std::cout.flush();
    return true;
}

// The page that loads an Emscripten build.
//
// Every --wasm build gets one, because a .js loader on its own is not
// something a person can open -- it is something a page includes. Two shells,
// picked by what the program draws with: a gfx program wants a canvas and
// nothing else in the way, and a console program wants somewhere for
// io.println to land, since a browser has no stdout.
//
// `jsName` is the loader's file name, not its path: the page and the loader
// are written side by side, so a relative src is what keeps the pair movable.
static bool nexaWriteWasmHtml(const std::filesystem::path& htmlPath,
                              const std::string& jsName,
                              bool canvas) {
    std::ofstream html(htmlPath);
    if (!html) return false;

    html << "<!DOCTYPE html>\n<html><head><meta charset=\"utf-8\"><title>Nexa</title>\n";
    if (canvas) {
        html << "<style>html,body{margin:0;height:100%;background:#111;color:#ccc;";
        html << "display:flex;flex-direction:column;align-items:center;justify-content:center;";
        html << "font:14px sans-serif}</style>\n";
        html << "</head><body>\n<canvas id=\"canvas\" oncontextmenu=\"event.preventDefault()\"></canvas>\n";
        html << "<div id=\"nexa-status\">Loading\xE2\x80\xA6</div>\n";
        html << "<script>\n";
        html << "var nexaStatus=document.getElementById('nexa-status');\n";
        html << "var Module={\n";
        html << "  canvas:document.getElementById('canvas'),\n";
        html << "  printErr:function(t){if(nexaStatus)nexaStatus.textContent=t;},\n";
        html << "  onAbort:function(r){if(nexaStatus)nexaStatus.textContent=String(r);},\n";
        html << "  onRuntimeInitialized:function(){if(nexaStatus)nexaStatus.remove();}\n";
        html << "};\n";
        html << "</script>\n";
    } else {
        // No canvas, so the page is the terminal the program does not have.
        // print and printErr both land in the same block, in the order they
        // were written, which is what a console program's output looks like.
        html << "<style>html,body{margin:0;min-height:100%;background:#111;color:#ccc;";
        html << "font:14px ui-monospace,SFMono-Regular,Consolas,monospace}";
        html << "#nexa-out{margin:0;padding:16px;white-space:pre-wrap;word-break:break-word}";
        html << "#nexa-out.waiting{color:#777}</style>\n";
        html << "</head><body>\n<pre id=\"nexa-out\" class=\"waiting\">Loading\xE2\x80\xA6</pre>\n";
        html << "<script>\n";
        html << "var nexaOut=document.getElementById('nexa-out');\n";
        html << "var nexaStarted=false;\n";
        html << "function nexaWrite(t){\n";
        html << "  if(!nexaStarted){nexaOut.textContent='';nexaOut.className='';nexaStarted=true;}\n";
        html << "  nexaOut.textContent+=t+'\\n';\n";
        html << "}\n";
        html << "var Module={\n";
        html << "  print:nexaWrite,\n";
        html << "  printErr:nexaWrite,\n";
        html << "  onAbort:function(r){nexaWrite(String(r));}\n";
        html << "};\n";
        html << "</script>\n";
    }
    html << "<script src=\"" << jsName << "\"></script>\n</body></html>\n";
    html.close();
    return true;
}

// A Windows program that can never throw does not need the C++ exception runtime, but the
// static libc++ it links pulls that runtime in anyway, and with it the C++ demangler and
// mingw's own printf and strtod: ~200KB that every program using a string, slice or map
// carried, against 14KB for one that did not. The ways in, each closed here:
//   - operator new throws bad_alloc: replaced by one that aborts, which is what an
//     uncaught bad_alloc in a program without exceptions comes to anyway;
//   - std::string's members are prebuilt in libc++ with exceptions on: instantiated here
//     instead, so they are compiled with -fno-exceptions like the rest of the program;
//   - libc++'s abort message goes through fprintf: its documented hook is overridden;
//   - the terminate handler names exception types with __cxa_demangle: nothing is ever
//     thrown, so it gets a stub;
//   - std::to_string lives in the same prebuilt object as the string members: calls to it
//     are rewritten to __nexa_to_string, which formats the same way.
// Linux has the same shape with libstdc++ (138KB against 14KB), closed the same way through
// its own hooks. Each half is guarded by the library it was measured on (llvm-mingw's libc++,
// libstdc++ off Windows); any other gets only the to_string stand-in.
// Windows executables, below the C runtime's floor. MinGW's crt2.o starts a program with
// ~6KB of code a Nexa program has no use for -- the pseudo-relocator (and its fprintf
// error path), an unhandled-exception filter, TLS callbacks, x87 setup -- which was most
// of hello world's 13.8KB. The UCRT initialises itself inside its own DLL, so a program
// that runs no threads and throws nothing needs only what is below: say what kind of app
// this is, build argv when main takes it, and exit() with main's answer, which runs the
// atexit handlers (global destructors among them) and flushes stdio. Global constructors
// still run: MinGW's main calls __main, as it always did.
//
// atexit is crt2.o's own; here it is the UCRT's process-wide list, the one exit() runs.
// Linked with -nostartfiles -e __nexa_entry and --disable-runtime-pseudo-reloc, so a
// program that would have needed the relocator fails to link instead of misbehaving, and
// NexaC then builds it the ordinary way.
//
// Two more pieces of MinGW are replaced, each of which cost a 512-byte block of the file.
// __main, which MinGW's main calls first to run the global constructors: libmingw32's
// carries unwind data (.pdata), a word of .data and a pointer the loader must relocate.
// This one walks the same linker-made lists, finds them PC-relative (hidden), and keeps its
// flag in .bss. And _load_config_used: lld links libmingwex's 312-byte load configuration
// into every program it can, for Control Flow Guard, which these programs are not built
// with; its pointers were the only relocations left. Defining it here with a size of zero
// makes lld write no load configuration at all, as MinGW programs had none before it.
// Hello world: 4,096 -> 1,536 bytes, with .rdata merged into .text by the link flags.
#ifdef _WIN32
static std::string nexaWinEntryCpp(bool withArgs, bool guiApp) {
    std::string s = "\n#include <stdlib.h>\n#include <corecrt_startup.h>\n";
    s += "extern \"C\" int __cdecl atexit(void (__cdecl* __nexa_f)(void)) { return _crt_atexit(__nexa_f); }\n";
    // MinGW's handler, kept: a CRT call given a bad argument returns its error, as it did,
    // instead of the UCRT's default, which ends the process.
    s += "static void __cdecl __nexa_invalid_param(const wchar_t*, const wchar_t*, const wchar_t*, unsigned int, "
         "uintptr_t) {}\n";
    s += "extern \"C\" void __nexa_entry(void) {\n";
    s += guiApp ? "    _set_app_type(_crt_gui_app);\n" : "    _set_app_type(_crt_console_app);\n";
    s += "    _set_invalid_parameter_handler(__nexa_invalid_param);\n";
    if (withArgs) {
        s += "    _configure_narrow_argv(_crt_argv_unexpanded_arguments);\n";
        s += "    exit(main(*__p___argc(), *__p___argv()));\n";
    } else {
        s += "    exit(main());\n";
    }
    s += "}\n";
    s += "typedef void (*__nexa_ctor_fn)(void);\n"
         "extern \"C\" __attribute__((visibility(\"hidden\"))) __nexa_ctor_fn __CTOR_LIST__[];\n"
         "extern \"C\" __attribute__((visibility(\"hidden\"))) __nexa_ctor_fn __DTOR_LIST__[];\n"
         "static void __cdecl __nexa_do_dtors(void) {\n"
         "    for (__nexa_ctor_fn* __p = __DTOR_LIST__ + 1; *__p; __p++) (*__p)();\n"
         "}\n"
         "extern \"C\" void __main(void) {\n"
         "    static bool __done;\n"
         "    if (__done) return;\n"
         "    __done = true;\n"
         "    unsigned long long __n = (unsigned long long)__CTOR_LIST__[0];\n"
         "    if (__n == (unsigned long long)-1) for (__n = 0; __CTOR_LIST__[__n + 1]; __n++) {}\n"
         "    for (; __n >= 1; __n--) __CTOR_LIST__[__n]();\n"
         "    atexit(__nexa_do_dtors);\n"
         "}\n"
         "extern \"C\" { alignas(8) extern const unsigned long long _load_config_used[1];\n"
         "               alignas(8) const unsigned long long _load_config_used[1] = {0}; }\n";
    return s;
}
#endif

// Linux executables, the same way. glibc's crt1.o, crti/crtn and the compiler's crtbegin/
// crtend wrap every program in _init/_fini stubs, transactional-memory registration and an
// .eh_frame for them -- and GNU ld's separate-code layout (the default since binutils 2.31)
// then gives the headers, the code, the constants and the data a 4KB page each, which is
// what made hello world 14.4KB for 3KB of content. Here _start is crt1's own few
// instructions, handing argc, argv, the environment and ld.so's finaliser to glibc's
// __libc_start_main, which (since glibc 2.34) runs the global constructors itself, then
// main, then exit() with its answer: atexit handlers, global destructors, stdio flushed.
// Threads and thread-locals are set up by ld.so before _start, as they always were.
// Linked -nostartfiles with -z noseparate-code, which packs headers, code and constants
// into one read+execute segment (the layout before binutils 2.31, and what lld does); the
// data stays apart and RELRO is kept. Hello world: 14,392 -> 5,336 bytes on x86-64.
// glibc 2.34+ on x86-64 and aarch64 only; anything else is refused at compile time, and
// NexaC builds the ordinary way.
#if defined(__linux__) && (defined(__x86_64__) || defined(__aarch64__))
static const char* kNexaLinuxEntry = R"NEXAENTRY(
#include <features.h>
#if !defined(__GLIBC__) || __GLIBC__ != 2 || __GLIBC_MINOR__ < 34 || !(defined(__x86_64__) || defined(__aarch64__))
#error "NexaC's own entry point is for glibc 2.34+ on x86-64 and aarch64"
#endif
extern "C" {
// crtbegin's: the handle global destructors are registered under.
void* __dso_handle __attribute__((visibility("hidden"))) = &__dso_handle;
// crt1's: tells libio this program uses the current stdio ABI.
extern const int _IO_stdin_used;
const int _IO_stdin_used = 0x20000;
}
__asm__(
#if defined(__x86_64__)
        ".att_syntax prefix\n"
#endif
        ".text\n.globl _start\n.type _start,@function\n_start:\n"
#if defined(__x86_64__)
#if defined(__CET__)
        "endbr64\n"
#endif
        "xor %ebp, %ebp\n"           // the outermost frame
        "mov %rdx, %r9\n"            // ld.so's finaliser
        "pop %rsi\n"                 // argc
        "mov %rsp, %rdx\n"           // argv
        "and $-16, %rsp\n"
        "push %rax\n"
        "push %rsp\n"                // stack end
        "xor %r8d, %r8d\n"           // fini, init: glibc runs them itself
        "xor %ecx, %ecx\n"
        "lea main(%rip), %rdi\n"
        "call *__libc_start_main@GOTPCREL(%rip)\n"
        "hlt\n"
#else
#if defined(__ARM_FEATURE_BTI_DEFAULT)
        "bti c\n"
#endif
        "mov x29, #0\n"
        "mov x30, #0\n"
        "mov x5, x0\n"               // ld.so's finaliser
        "ldr x1, [sp]\n"             // argc
        "add x2, sp, #8\n"           // argv
        "mov x6, sp\n"               // stack end
        "adrp x0, main\n"
        "add x0, x0, :lo12:main\n"
        "mov x3, #0\n"               // init, fini: glibc runs them itself
        "mov x4, #0\n"
        "bl __libc_start_main\n"
        "brk #0\n"
#endif
        ".size _start, .-_start\n");
)NEXAENTRY";
#include <gnu/libc-version.h>
// The glibc this machine links against is the one NexaC runs on. Before 2.34,
// __libc_start_main left the constructors to crt1's init argument: not tried there at all,
// rather than failing one compile per build.
static bool nexaGlibcHasStartMainInit() {
    int major = 0, minor = 0;
    return std::sscanf(gnu_get_libc_version(), "%d.%d", &major, &minor) == 2 && (major > 2 || (major == 2 && minor >= 34));
}
#endif

static const char* kNexaSlimRuntime = R"NEXASLIM(#include <charconv>
#include <cstdio>
#include <cstdlib>
#include <new>
#include <string>
#if defined(__MINGW32__) && defined(_LIBCPP_VERSION)
void* operator new(std::size_t __n) { void* __p = std::malloc(__n ? __n : 1); if (!__p) std::abort(); return __p; }
void* operator new[](std::size_t __n) { return ::operator new(__n); }
void* operator new(std::size_t __n, const std::nothrow_t&) noexcept { return std::malloc(__n ? __n : 1); }
void* operator new[](std::size_t __n, const std::nothrow_t&) noexcept { return std::malloc(__n ? __n : 1); }
void operator delete(void* __p) noexcept { std::free(__p); }
void operator delete[](void* __p) noexcept { std::free(__p); }
void operator delete(void* __p, std::size_t) noexcept { std::free(__p); }
void operator delete[](void* __p, std::size_t) noexcept { std::free(__p); }
void operator delete(void* __p, const std::nothrow_t&) noexcept { std::free(__p); }
void operator delete[](void* __p, const std::nothrow_t&) noexcept { std::free(__p); }
extern "C" char* __cxa_demangle(const char*, char*, std::size_t*, int* __s) { if (__s) *__s = -2; return nullptr; }
// Match libc++'s own verbose_abort.cpp: newer headers declare this between
// _LIBCPP_BEGIN/END_EXPLICIT_ABI_ANNOTATIONS (which pop the abi_tag that
// _LIBCPP_BEGIN_NAMESPACE_STD pushes). Defining it without that wrap adds an
// abi_tag the declaration does not have → "cannot add 'abi_tag' attribute in a
// redeclaration", and NexaC falls back from MinGW clang++ to g++.
_LIBCPP_BEGIN_NAMESPACE_STD
#if defined(_LIBCPP_BEGIN_EXPLICIT_ABI_ANNOTATIONS)
_LIBCPP_BEGIN_EXPLICIT_ABI_ANNOTATIONS
#endif
[[noreturn]] void __libcpp_verbose_abort(const char* __m, ...) noexcept {
    std::fputs(__m, stderr);
    std::fputs("\n", stderr);
    std::abort();
}
#if defined(_LIBCPP_END_EXPLICIT_ABI_ANNOTATIONS)
_LIBCPP_END_EXPLICIT_ABI_ANNOTATIONS
#endif
_LIBCPP_END_NAMESPACE_STD
template class std::basic_string<char>;
template class std::basic_string<wchar_t>;  // WinHTTP and the file APIs take wide text
// The one free function libc++ also keeps prebuilt: "text" + s. A single use of it
// brought the exception runtime and mingw's printf back (16KB -> 90KB).
template std::basic_string<char> std::operator+(const char*, const std::basic_string<char>&);
template std::basic_string<wchar_t> std::operator+(const wchar_t*, const std::basic_string<wchar_t>&);
// A function-local static is initialised under __cxa_guard_acquire, whose failure path in
// libc++abi reports through fprintf and the exception runtime. The same protocol without it:
// the guard's first byte says done (the Itanium layout the compiler's own fast path reads),
// and one recursive lock serialises first runs, so each static is still initialised once,
// thread-safely. A spin lock: it is only ever contended while a static is first built.
extern "C" __declspec(dllimport) unsigned long __stdcall GetCurrentThreadId(void);
extern "C" __declspec(dllimport) int __stdcall SwitchToThread(void);
static long __nexa_guard_owner = 0;
static int __nexa_guard_depth = 0;
static void __nexa_guard_lock() {
    const long __me = (long)GetCurrentThreadId();
    if (__atomic_load_n(&__nexa_guard_owner, __ATOMIC_ACQUIRE) == __me) { ++__nexa_guard_depth; return; }
    long __free = 0;
    while (!__atomic_compare_exchange_n(&__nexa_guard_owner, &__free, __me, false, __ATOMIC_ACQUIRE, __ATOMIC_RELAXED)) {
        __free = 0;
        SwitchToThread();
    }
    __nexa_guard_depth = 1;
}
static void __nexa_guard_unlock() {
    if (--__nexa_guard_depth == 0) __atomic_store_n(&__nexa_guard_owner, 0L, __ATOMIC_RELEASE);
}
extern "C" int __cxa_guard_acquire(long long* __g) {
    if (__atomic_load_n(reinterpret_cast<unsigned char*>(__g), __ATOMIC_ACQUIRE)) return 0;
    __nexa_guard_lock();
    if (*reinterpret_cast<unsigned char*>(__g)) { __nexa_guard_unlock(); return 0; }
    return 1;
}
extern "C" void __cxa_guard_release(long long* __g) {
    __atomic_store_n(reinterpret_cast<unsigned char*>(__g), (unsigned char)1, __ATOMIC_RELEASE);
    __nexa_guard_unlock();
}
extern "C" void __cxa_guard_abort(long long*) { __nexa_guard_unlock(); }
#elif defined(__GLIBCXX__) && !defined(_WIN32)
// The same on Linux, where the static libstdc++ comes in through operator new, the
// prebuilt string members and the std::__throw_* functions its headers call even under
// -fno-exceptions. Weak: the linker takes these instead of pulling the library's object,
// and if some newer libstdc++ still needs that object for another symbol, its strong
// definitions win rather than clash.
#define __NEXA_W __attribute__((weak))
__NEXA_W void* operator new(std::size_t __n) { void* __p = std::malloc(__n ? __n : 1); if (!__p) std::abort(); return __p; }
__NEXA_W void* operator new[](std::size_t __n) { return ::operator new(__n); }
__NEXA_W void* operator new(std::size_t __n, const std::nothrow_t&) noexcept { return std::malloc(__n ? __n : 1); }
__NEXA_W void* operator new[](std::size_t __n, const std::nothrow_t&) noexcept { return std::malloc(__n ? __n : 1); }
__NEXA_W void operator delete(void* __p) noexcept { std::free(__p); }
__NEXA_W void operator delete[](void* __p) noexcept { std::free(__p); }
__NEXA_W void operator delete(void* __p, std::size_t) noexcept { std::free(__p); }
__NEXA_W void operator delete[](void* __p, std::size_t) noexcept { std::free(__p); }
__NEXA_W void operator delete(void* __p, const std::nothrow_t&) noexcept { std::free(__p); }
__NEXA_W void operator delete[](void* __p, const std::nothrow_t&) noexcept { std::free(__p); }
[[noreturn]] static void __nexa_cxx_fail(const char* __m) {
    std::fflush(stdout);
    std::fputs(__m, stderr);
    std::fputs("\n", stderr);
    std::abort();
}
namespace std {
__NEXA_W void __throw_bad_exception() { __nexa_cxx_fail("bad_exception"); }
__NEXA_W void __throw_bad_alloc() { __nexa_cxx_fail("out of memory"); }
__NEXA_W void __throw_bad_array_new_length() { __nexa_cxx_fail("bad array new length"); }
__NEXA_W void __throw_bad_cast() { __nexa_cxx_fail("bad cast"); }
__NEXA_W void __throw_bad_typeid() { __nexa_cxx_fail("bad typeid"); }
__NEXA_W void __throw_logic_error(const char* __s) { __nexa_cxx_fail(__s); }
__NEXA_W void __throw_domain_error(const char* __s) { __nexa_cxx_fail(__s); }
__NEXA_W void __throw_invalid_argument(const char* __s) { __nexa_cxx_fail(__s); }
__NEXA_W void __throw_length_error(const char* __s) { __nexa_cxx_fail(__s); }
__NEXA_W void __throw_out_of_range(const char* __s) { __nexa_cxx_fail(__s); }
__NEXA_W void __throw_out_of_range_fmt(const char* __s, ...) { __nexa_cxx_fail(__s); }
__NEXA_W void __throw_runtime_error(const char* __s) { __nexa_cxx_fail(__s); }
__NEXA_W void __throw_range_error(const char* __s) { __nexa_cxx_fail(__s); }
__NEXA_W void __throw_overflow_error(const char* __s) { __nexa_cxx_fail(__s); }
__NEXA_W void __throw_underflow_error(const char* __s) { __nexa_cxx_fail(__s); }
__NEXA_W void __throw_system_error(int) { __nexa_cxx_fail("system error"); }
__NEXA_W void __throw_bad_function_call() { __nexa_cxx_fail("bad function call"); }
}
// libstdc++'s own prebuilt string code stays (it is faster than a copy compiled here: 23%
// on string building). It was built with exceptions, so its cleanup landing pads name
// the unwinder and the personality routine; every throw above aborts, so those pads can
// never run, and these stand-ins keep the linker from bringing the real ones.
extern "C" {
__NEXA_W void* __cxa_begin_catch(void*) noexcept { std::abort(); }
__NEXA_W void __cxa_end_catch() { std::abort(); }
__NEXA_W void __cxa_rethrow() { std::abort(); }
__NEXA_W void _Unwind_Resume(void*) { std::abort(); }
__NEXA_W int __gxx_personality_v0(int, int, unsigned long long, void*, void*) { std::abort(); }
__NEXA_W const void* _ZTIN10__cxxabiv115__forced_unwindE[2] = {nullptr, nullptr};
}
// A function-local static is initialised under __cxa_guard_acquire, whose error path in
// libstdc++ throws. The same protocol without it: the first byte of the guard says done,
// and one recursive lock (as libstdc++'s own slow path uses) serialises first runs, so a
// static that is still initialised once, thread-safely. Generic Itanium guard layout only
// (x86-64, aarch64) and glibc's recursive initializer; anything else keeps the library's.
#if (defined(__x86_64__) || defined(__aarch64__)) && defined(__GLIBC__)
#include <pthread.h>
#ifdef PTHREAD_RECURSIVE_MUTEX_INITIALIZER_NP
static pthread_mutex_t __nexa_guard_mx = PTHREAD_RECURSIVE_MUTEX_INITIALIZER_NP;
extern "C" __NEXA_W int __cxa_guard_acquire(long long* __g) {
    if (__atomic_load_n(reinterpret_cast<unsigned char*>(__g), __ATOMIC_ACQUIRE)) return 0;
    pthread_mutex_lock(&__nexa_guard_mx);
    if (*reinterpret_cast<unsigned char*>(__g)) {
        pthread_mutex_unlock(&__nexa_guard_mx);
        return 0;
    }
    return 1;
}
extern "C" __NEXA_W void __cxa_guard_release(long long* __g) {
    __atomic_store_n(reinterpret_cast<unsigned char*>(__g), (unsigned char)1, __ATOMIC_RELEASE);
    pthread_mutex_unlock(&__nexa_guard_mx);
}
extern "C" __NEXA_W void __cxa_guard_abort(long long*) { pthread_mutex_unlock(&__nexa_guard_mx); }
#endif
#endif
#undef __NEXA_W
#endif
)NEXASLIM";

// __nexa_to_string, which std::to_string( calls are rewritten to on Windows (see
// nexaRewriteToString): libc++ keeps std::to_string in the prebuilt object the slimming
// keeps out. Always emitted when the rewrite runs — including under libstdc++ and an
// MSVC-targeted clang — so a machine with both LLVM and MinGW still builds. snprintf
// rather than to_chars: MSVC's clang ships <charconv> without a usable to_chars.
static const char* kNexaToStringHelpers = R"NEXASLIM(#include <cstdio>
#include <string>
template <class __T> static std::string __nexa_to_string_i(const char* __fmt, __T __v) {
    const int __n = std::snprintf(nullptr, 0, __fmt, __v);
    std::string __s(__n > 0 ? (size_t)__n : 0, '\0');
    if (__n > 0) std::snprintf(&__s[0], (size_t)__n + 1, __fmt, __v);
    return __s;
}
[[maybe_unused]] static std::string __nexa_to_string(int __v) { return __nexa_to_string_i("%d", __v); }
[[maybe_unused]] static std::string __nexa_to_string(long __v) { return __nexa_to_string_i("%ld", __v); }
[[maybe_unused]] static std::string __nexa_to_string(long long __v) { return __nexa_to_string_i("%lld", __v); }
[[maybe_unused]] static std::string __nexa_to_string(unsigned __v) { return __nexa_to_string_i("%u", __v); }
[[maybe_unused]] static std::string __nexa_to_string(unsigned long __v) { return __nexa_to_string_i("%lu", __v); }
[[maybe_unused]] static std::string __nexa_to_string(unsigned long long __v) { return __nexa_to_string_i("%llu", __v); }
[[maybe_unused]] static std::string __nexa_to_string(long double __v) { return __nexa_to_string_i("%Lf", __v); }
[[maybe_unused]] static std::string __nexa_to_string(double __v) { return __nexa_to_string_i("%f", __v); }
[[maybe_unused]] static std::string __nexa_to_string(float __v) { return __nexa_to_string((double)__v); }
)NEXASLIM";

// A program that does throw keeps the exception runtime, but not everything around it. The
// runtime prints an uncaught exception's type through the C++ demangler (~127KB on Windows,
// ~70KB on Linux) and, on Windows, through mingw's own printf. Nexa's own terminate
// handler (emitted with every program that can throw -- see Modules::getCppIncludes)
// replaces the stock one, which used both, so:
//   - the demangler gets a stub;
//   - Windows: libc++abi's message routine prints through the C runtime, and the string
//     members and std::to_string come from the program, as in kNexaSlimRuntime (compiled
//     with exceptions here, so they throw exactly as the library's do).
// Weak throughout: a library object needed for something else wins rather than clashes.
static const char* kNexaSlimExceptRuntime = R"NEXASLIM(#include <cstdarg>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <string>
extern "C" __attribute__((weak)) char* __cxa_demangle(const char*, char*, std::size_t*, int* __s) {
    if (__s) *__s = -2;
    return nullptr;
}
#if defined(__MINGW32__) && defined(_LIBCPP_VERSION)
extern "C" __attribute__((weak)) void __abort_message(const char* __f, ...) {
    std::fflush(stdout);
    va_list __ap;
    va_start(__ap, __f);
    std::vfprintf(stderr, __f, __ap);
    va_end(__ap);
    std::fputc('\n', stderr);
    std::abort();
}
template class std::basic_string<char>;
template class std::basic_string<wchar_t>;
#endif
)NEXASLIM";

// std::to_string( -> __nexa_to_string( in generated C++, outside string and char literals
// (so a Nexa string that happens to spell it is left alone).
static std::string nexaRewriteToString(const std::string& cpp) {
    static const std::string from = "std::to_string(";
    static const std::string to = "__nexa_to_string(";
    std::string out;
    out.reserve(cpp.size() + 1024);
    size_t i = 0;
    while (i < cpp.size()) {
        const char c = cpp[i];
        if (c == '"' || c == '\'') {
            // A raw string R"delim( ... )delim" runs to its own terminator.
            if (c == '"' && i > 0 && cpp[i - 1] == 'R') {
                const size_t open = cpp.find('(', i);
                if (open != std::string::npos) {
                    const std::string term = ")" + cpp.substr(i + 1, open - i - 1) + "\"";
                    const size_t close = cpp.find(term, open);
                    const size_t end = close == std::string::npos ? cpp.size() : close + term.size();
                    out.append(cpp, i, end - i);
                    i = end;
                    continue;
                }
            }
            size_t j = i + 1;
            while (j < cpp.size() && cpp[j] != c) {
                if (cpp[j] == '\\') j++;
                j++;
            }
            const size_t end = j < cpp.size() ? j + 1 : cpp.size();
            out.append(cpp, i, end - i);
            i = end;
            continue;
        }
        if (c == '/' && i + 1 < cpp.size() && (cpp[i + 1] == '/' || cpp[i + 1] == '*')) {
            const bool line = cpp[i + 1] == '/';
            const size_t end = cpp.find(line ? "\n" : "*/", i + 2);
            const size_t stop = end == std::string::npos ? cpp.size() : end + (line ? 0 : 2);
            out.append(cpp, i, stop - i);
            i = stop;
            continue;
        }
        if (c == 's' && cpp.compare(i, from.size(), from) == 0 &&
            (i == 0 || !(std::isalnum((unsigned char)cpp[i - 1]) || cpp[i - 1] == '_' || cpp[i - 1] == ':'))) {
            out += to;
            i += from.size();
            continue;
        }
        out += c;
        i++;
    }
    return out;
}

// node and a page take output a line at a time, and Emscripten holds each
// stream's unfinished line on its own: `io.print("x")` and then an error left
// "x" waiting until the program ended, so it came out after the error. This
// keeps the order a terminal shows: a stream that is about to take a byte
// first hands on what the other one holds. That costs a line break where the
// held text was cut, but nothing is moved. Without a filesystem the lines are
// held here, in place of printChar's buffers (Emscripten's are internal), and
// the exit flush empties these; with one, in the two TTYs (TTY's own postset is
// kept as it was). Only for a program that writes to stderr at all.
static const char* kNexaWasmOrderLib = R"NEXA_JS(addToLibrary({
#if SYSCALLS_REQUIRE_FILESYSTEM
  $TTY__postset: () => {
    addAtInit('TTY.init();');
    addAtExit('TTY.shutdown();');
    return '{var o=TTY.default_tty_ops,e=TTY.default_tty1_ops,po=o.put_char,pe=e.put_char,so,se;' +
      'o.put_char=(t,v)=>{so=t;se&&se.output.length&&e.fsync(se);po(t,v)};' +
      'e.put_char=(t,v)=>{se=t;so&&so.output.length&&o.fsync(so);pe(t,v)}}';
  },
#else
  $nexaHeld: [null, [], []],
  $flush_NO_FILESYSTEM__deps: ['$printChar', '$nexaHeld'],
  $flush_NO_FILESYSTEM: () => {
#if hasExportedSymbol('fflush')
    _fflush(0);
#endif
    if (nexaHeld[1].length) printChar(1, 10);
    if (nexaHeld[2].length) printChar(2, 10);
  },
  $printChar__internal: false,
  $printChar__deps: ['$nexaHeld', '$UTF8ArrayToString'],
  $printChar: (stream, curr) => {
    var buffer = nexaHeld[stream], other = nexaHeld[3 - stream];
    if (other.length) {
      (stream === 1 ? err : out)(UTF8ArrayToString(other));
      other.length = 0;
    }
    if (!curr || curr === 10) {
      (stream === 1 ? out : err)(UTF8ArrayToString(buffer));
      buffer.length = 0;
    } else {
      buffer.push(curr);
    }
  },
#endif
});
)NEXA_JS";

// Emscripten treats bare `-s` as a settings flag (not strip). Never reuse the native link line.
static std::string nexaWasmCompileCmd(
    const WasmTool& tool,
    const std::string& cppPath,
    const std::string& outPath,
    const std::string& opt,
    bool noExceptions,
    bool noRtti,
    bool linkHttp,
    bool linkThread,
    bool linkGfx,
    bool linkGfx3d,
    bool singleFile,
    bool sleeps,
    bool closure,
    const std::vector<std::string>& linkInputs,
    const std::string& assetFlags,
    const std::string& jsLib
) {
#ifdef _WIN32
    std::string cmd = (tool.cxx.find(' ') != std::string::npos) ? ("\"" + tool.cxx + "\"") : tool.cxx;
#else
    std::string cmd = "\"" + tool.cxx + "\"";
#endif
    cmd += " -std=c++17 ";
    cmd += opt;
    cmd += " -DNEXA_WASM=1";
    cmd += " -fwrapv";  // a Nexa int wraps on overflow, as in a native build
    if (tool.kind == WasmKind::Emscripten || tool.cxx.find("clang") != std::string::npos) {
        cmd += " -Wno-parentheses-equality -Wno-return-type-c-linkage";
    }
    if (noRtti) cmd += " -fno-rtti";
    if (noExceptions) cmd += " -fno-exceptions";
    // A program that keeps C++'s exceptions (inline_cpp, a C++ header) needs them
    // caught: Emscripten's default only throws, so the first throw aborted. The
    // WebAssembly instructions for them are in every browser since 2022 and node 17,
    // and are smaller and faster than Emscripten's JavaScript ones.
    else if (tool.kind == WasmKind::Emscripten) cmd += " -fwasm-exceptions";
    cmd += " \"" + cppPath + "\"";
    if (tool.kind == WasmKind::Emscripten) {
        cmd += " -sALLOW_MEMORY_GROWTH=1 -sEXIT_RUNTIME=1";
        // The stack Emscripten gives is 64KB, where a desktop program has 1MB (Windows)
        // or 8MB: a long expression or deep recursion ran out of it. 1MB is memory
        // reserved, not bytes in the file.
        cmd += " -sSTACK_SIZE=1MB";
        // Size, as for the desktop: emmalloc is the small allocator (about 5KB less
        // than dlmalloc, within a few percent of its speed), and the loader is only
        // for a page and for node, not for d8 or a bare worker. A thread's worker is
        // added back by -pthread itself.
        cmd += " -sMALLOC=emmalloc -sENVIRONMENT=web,node";
        // Closure shrinks the loader by half or more (std/gfx's 98KB to 54KB). Not
        // with inline_cpp, a C++ header or a linked object, whose JavaScript (EM_JS,
        // EM_ASM) NexaC has not seen and closure could rename.
        if (closure) cmd += " --closure 1";
        if (linkHttp) cmd += " -sFETCH=1";
        // gfx3d.present yields with emscripten_sleep so the page can
        // composite, exactly as std/gfx does; so does time.sleep on the page's thread.
        if (linkHttp || linkGfx || linkGfx3d || sleeps) cmd += " -sASYNCIFY";
        if (linkThread) cmd += " -pthread -sPTHREAD_POOL_SIZE=4";
        // FORCE_FILESYSTEM is gfx's: the file picker and the drop path need it.
        if (linkGfx) cmd += " -sFORCE_FILESYSTEM=1";
        // Baking the .wasm into the .js is the default because a separate
        // .wasm cannot be fetched over file:// -- a browser refuses the
        // cross-origin request for it, so a three-file build only runs off a
        // server. One file opens by double-clicking the page. --wasm-split
        // is for when you are serving it anyway and want the .wasm cacheable
        // on its own.
        if (singleFile) cmd += " -sSINGLE_FILE=1";
        // nexapkg.json "assets": the project's files, inside the module.
        cmd += assetFlags;
        if (!jsLib.empty()) cmd += " --js-library \"" + jsLib + "\"";
    } else {
        cmd += " --target=wasm32-wasi";
        if (!tool.sysroot.empty()) {
            cmd += " --sysroot=\"";
            cmd += tool.sysroot;
            cmd += "\"";
        }
        cmd += " -ffunction-sections -fdata-sections -Wl,--gc-sections,--strip-all";
    }
    if (const char* nexaCxx = std::getenv("NEXA_CXXFLAGS")) {
        cmd += " ";
        cmd += nexaCxx;
    }
    for (const std::string& li : linkInputs) {
        cmd += " ";
        if (!li.empty() && li[0] == '-') cmd += li;
        else cmd += "\"" + li + "\"";
    }
    if (const char* nexaLd = std::getenv("NEXA_LDFLAGS")) {
        cmd += " ";
        cmd += nexaLd;
    }
    cmd += " -o \"" + outPath + "\"";
#ifndef _WIN32
    cmd += " 2>&1";
#endif
    return cmd;
}

static int runWasmOutput(const std::string& path, WasmKind kind) {
    if (kind == WasmKind::Emscripten) {
#ifdef _WIN32
        nexaRefreshWindowsToolPath();
#endif
        nexaPrependEmsdkRuntime(nexaDefaultEmsdkDir());
        if (!nexaCmdExists("node") && !nexaEnsureHostTool("node", "OpenJS.NodeJS.LTS", "nodejs")) {
            std::cerr << "[Nexa] Error: --run --wasm needs node. NexaC could not find or install it.\n";
            return 1;
        }
        return std::system(("node \"" + path + "\"").c_str());
    }
    if (nexaCmdExists("wasmtime")) return std::system(("wasmtime \"" + path + "\"").c_str());
    if (nexaCmdExists("wasmer")) return std::system(("wasmer run \"" + path + "\"").c_str());
    std::cerr << "[Nexa] Error: --run --wasm (WASI) needs wasmtime or wasmer on PATH.\n";
    return 1;
}

static bool nexaHasExt(const std::string& path, const char* ext) {
    std::string e = std::filesystem::path(path).extension().string();
    for (char& c : e) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return e == ext;
}

// --debug runtime checks: what the backend compiler is asked to bake into the executable.
// Ordered strongest-first; nexaProbeSanitizer() walks down the list until one links, so a
// toolchain that ships no sanitizer runtime still produces a debuggable (-g) binary.
enum class NexaSanitizer {
    AddressUndefined,  // ASan + UBSan: needs libclang_rt.asan and libclang_rt.ubsan
    Undefined,         // UBSan through the toolchain's runtime: needs libclang_rt.ubsan
    UndefinedTrap,     // UBSan in trap mode: no runtime library; UB aborts on a trap instruction
    None,              // -g only: symbols for a debugger, no added checks
};

// Compiler flags for one level. Never includes -g: every --debug build gets that anyway.
static std::string nexaSanitizerFlags(NexaSanitizer s) {
    switch (s) {
        case NexaSanitizer::AddressUndefined: return "-fsanitize=address,undefined";
        case NexaSanitizer::Undefined:        return "-fsanitize=undefined";
        // -fsanitize-trap turns each check into a trap instruction instead of a call into the
        // UBSan runtime, so this level links on toolchains that ship no sanitizer libraries.
        case NexaSanitizer::UndefinedTrap:    return "-fsanitize=undefined -fsanitize-trap=undefined";
        case NexaSanitizer::None:             break;
    }
    return "";
}

// Named by flag rather than by promise: how a caught error is reported (a printed diagnostic or
// a bare trap) depends on which sanitizer runtime the toolchain ships. Some, like the one bundled
// with zig's clang, abort on SIGILL without printing anything.
static const char* nexaSanitizerLabel(NexaSanitizer s) {
    switch (s) {
        case NexaSanitizer::AddressUndefined: return "address + undefined (-fsanitize=address,undefined)";
        case NexaSanitizer::Undefined:        return "undefined behavior (-fsanitize=undefined)";
        case NexaSanitizer::UndefinedTrap:    return "undefined behavior, trap mode (-fsanitize-trap=undefined)";
        case NexaSanitizer::None:             break;
    }
    return "none (this C++ toolchain ships no linkable sanitizer runtime)";
}

// Pick the strongest sanitizer level this toolchain can actually link, by compiling a 3-line
// throwaway program once per level. Probing beats retrying the real build: a program that fails
// to compile for the user's own reasons then reports that error once instead of four times.
static NexaSanitizer nexaProbeSanitizer(const std::string& cxx, const std::string& targetFlags) {
    namespace fs = std::filesystem;
    std::string pidStr;
#ifdef _WIN32
    pidStr = std::to_string(GetCurrentProcessId());
    const std::string exeSuffix = ".exe";
    const std::string quiet = " >nul 2>&1";
#else
    pidStr = std::to_string(getpid());
    const std::string exeSuffix = "";
    const std::string quiet = " >/dev/null 2>&1";
#endif
    std::error_code ec;
    fs::path src = fs::temp_directory_path(ec) / ("neaxc_sanprobe_" + pidStr + ".cpp");
    fs::path bin = fs::temp_directory_path(ec) / ("neaxc_sanprobe_" + pidStr + exeSuffix);
    if (ec) return NexaSanitizer::None;
    {
        std::ofstream probe(src);
        if (!probe) return NexaSanitizer::None;
        probe << "int main() { return 0; }\n";
    }
#ifdef _WIN32
    // llvm-mingw's ASan (and often UBSan) links against a DLL that sits next
    // to clang++. The probe can see that DLL via the PATH we prepended, but a
    // later `./prog.exe` from a shell usually cannot -- exit 127. Prefer trap
    // mode, which needs no runtime library.
    const NexaSanitizer levels[] = {
        NexaSanitizer::UndefinedTrap,
        NexaSanitizer::Undefined,
        NexaSanitizer::AddressUndefined,
    };
#else
    const NexaSanitizer levels[] = {
        NexaSanitizer::AddressUndefined,
        NexaSanitizer::Undefined,
        NexaSanitizer::UndefinedTrap,
    };
#endif
    NexaSanitizer chosen = NexaSanitizer::None;
    for (NexaSanitizer level : levels) {
#ifdef _WIN32
        std::string cmd = cxx + targetFlags;
#else
        std::string cmd = "\"" + cxx + "\"" + targetFlags;
#endif
        cmd += " -std=c++17 -g " + nexaSanitizerFlags(level);
        cmd += " \"" + src.string() + "\" -o \"" + bin.string() + "\"" + quiet;
        int ret = std::system(cmd.c_str());
        std::remove(bin.string().c_str());
        if (ret == 0) {
            chosen = level;
            break;
        }
    }
    std::remove(src.string().c_str());
    return chosen;
}

// A compile command with its link-only options taken out, for building a precompiled header:
// clang reads a -Xlinker argument or a library as one more input, and a header build with
// more than one input refuses its -o. What stays is every option the PCH must agree with.
static std::string nexaCompileOnly(const std::string& cmd) {
    std::vector<std::string> toks;
    std::string cur;
    bool quoted = false, any = false;
    for (char c : cmd) {
        if (c == '"') { quoted = !quoted; cur += c; any = true; continue; }
        if (c == ' ' && !quoted) {
            if (any) toks.push_back(cur);
            cur.clear();
            any = false;
            continue;
        }
        cur += c;
        any = true;
    }
    if (any) toks.push_back(cur);
    std::string out;
    for (size_t i = 0; i < toks.size(); i++) {
        const std::string& t = toks[i];
        if (t == "-Xlinker" || t == "-framework") { i++; continue; }
        // -static and -shared stay: on mingw they set __STATIC__ / __DYNAMIC__, which a
        // PCH has to agree on too.
        if (t.rfind("-Wl,", 0) == 0 || (t.size() > 2 && t[0] == '-' && t[1] == 'l')) continue;
        if (!out.empty()) out += ' ';
        out += t;
    }
    return out;
}

// Build the shell command for clang/g++/gcc. Linker flags are selected per object format:
// PE/COFF on Windows, Mach-O on macOS, and ELF on Linux.
// g++, gcc, c++ and anything living under a mingw directory drive GNU ld.
// clang++ can be either -- on Windows it usually targets MSVC and links with
// lld-link -- so it is not named here and gets the MSVC spelling, which is
// what it has always been given.
static bool nexaIsGnuDriver(const std::string& cxx) {
    std::string low = cxx;
    for (char& c : low) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    for (char& c : low) if (c == '\\') c = '/';
    if (low.find("mingw") != std::string::npos) return true;
    size_t slash = low.find_last_of('/');
    std::string base = slash == std::string::npos ? low : low.substr(slash + 1);
    if (base.size() > 4 && base.compare(base.size() - 4, 4, ".exe") == 0) base.resize(base.size() - 4);
    return base == "g++" || base == "gcc" || base == "c++" ||
           base.rfind("g++-", 0) == 0 || base.rfind("gcc-", 0) == 0;
}

// A shader path in a program is written relative to the program, the way an
// #include is. Tried as given first, so a path relative to the working
// directory still works.
// A whole file as bytes. Empty for one that is missing or unreadable, which the
// callers here treat the same way: nothing to translate.
static std::string nexaReadWholeFile(const std::string& path) {
    FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return std::string();
    std::string out;
    char buf[8192];
    size_t n;
    while ((n = std::fread(buf, 1, sizeof buf, f)) > 0) out.append(buf, n);
    std::fclose(f);
    return out;
}

// --- gfx3d.shader: the one dialect, translated for Vulkan ------------------
//
// A shader written the way the reference describes it -- aPos/aCol/aUV,
// uMVP/uTex/uTexOn, gl_FragColor -- is what the OpenGL driver compiles. Vulkan
// wants the same program spelled differently: a version, explicit locations,
// uniforms inside a push-constant block, a declared fragment output. That is a
// rewrite of declarations only, so this does nothing to the body: every
// reference is carried by a #define instead, which is both shorter and safer
// than rewriting code.
//
// Four variants come out, not one, because the two pipeline families a custom
// shader is built into differ in what they can offer it:
//   plain  -- the untextured pipelines: no descriptor set, and a vertex of
//             position and colour only. So no sampler is declared, aUV is a
//             macro for vec2(0.0), uTexOn is 0.0, and a texture fetch becomes
//             vec4(1.0) -- which is what makes an undeclared uTex vanish,
//             since a macro argument that is never emitted is never looked up.
//   tex    -- the textured pipelines: sampler at set 0, aUV a real attribute.
// A shader declaring its own #version and layouts is Vulkan GLSL already and
// is passed through untouched.
struct NexaShaderXlate {
    std::string vert[2];                  // 0 = plain, 1 = textured
    std::string frag[2];
    std::vector<std::string> uniforms;    // user uniforms, in the order declared
    bool verbatim = false;                // already Vulkan GLSL
    std::string error;
};

// Where the body starts: past the leading comments and blank lines, so a file
// that opens with an explanation is not mistaken for one with no #version.
static size_t nexaGlslFirstCode(const std::string& s) {
    size_t i = 0;
    while (i < s.size()) {
        while (i < s.size() && (s[i] == ' ' || s[i] == '\t' || s[i] == '\r' || s[i] == '\n')) ++i;
        if (i + 1 < s.size() && s[i] == '/' && s[i + 1] == '/') {
            const size_t eol = s.find('\n', i);
            if (eol == std::string::npos) return s.size();
            i = eol + 1;
            continue;
        }
        if (i + 1 < s.size() && s[i] == '/' && s[i + 1] == '*') {
            const size_t end = s.find("*/", i);
            if (end == std::string::npos) return s.size();
            i = end + 2;
            continue;
        }
        break;
    }
    return i;
}

// One declaration: "<keyword> <type> <name>;" with any spacing. Returns false
// for anything else, including a line that merely mentions the keyword.
static bool nexaGlslDecl(const std::string& line, const char* keyword,
                         std::string* type, std::string* name) {
    size_t i = line.find_first_not_of(" \t");
    if (i == std::string::npos) return false;
    const size_t klen = std::strlen(keyword);
    if (line.compare(i, klen, keyword) != 0) return false;
    i += klen;
    if (i >= line.size() || (line[i] != ' ' && line[i] != '\t')) return false;
    std::string tok[2];
    for (int k = 0; k < 2; ++k) {
        i = line.find_first_not_of(" \t", i);
        if (i == std::string::npos) return false;
        const size_t j = line.find_first_of(" \t;", i);
        if (j == std::string::npos) return false;
        tok[k] = line.substr(i, j - i);
        i = j;
    }
    i = line.find_first_not_of(" \t", i);
    if (i == std::string::npos || line[i] != ';') return false;
    *type = tok[0];
    *name = tok[1];
    return true;
}

static bool nexaGlslIsPrecision(const std::string& line) {
    const size_t i = line.find_first_not_of(" \t");
    return i != std::string::npos && line.compare(i, 10, "precision ") == 0;
}

// The three a shader is handed per vertex, at the locations the pipelines
// declare. Anything else is a shader asking for something gfx3d does not send.
static int nexaGlslAttrLoc(const std::string& name) {
    if (name == "aPos") return 0;
    if (name == "aCol") return 1;
    if (name == "aUV") return 2;
    return -1;
}

static NexaShaderXlate nexaTranslateShaderForVulkan(const std::string& vsrc,
                                                    const std::string& fsrc) {
    NexaShaderXlate out;
    const size_t vc = nexaGlslFirstCode(vsrc);
    const size_t fc = nexaGlslFirstCode(fsrc);
    const bool vVk = vsrc.compare(vc, 8, "#version") == 0;
    const bool fVk = fsrc.compare(fc, 8, "#version") == 0;
    if (vVk && fVk) {
        out.verbatim = true;
        out.vert[0] = out.vert[1] = vsrc;
        out.frag[0] = out.frag[1] = fsrc;
        return out;
    }
    if (vVk != fVk) {
        out.error = "one half names its own #version and the other does not. Either both are "
                    "written for Vulkan, or neither is and NexaC translates the pair";
        return out;
    }

    struct Var { std::string type, name; };
    std::vector<Var> attrs, varys;
    std::vector<Var> unis;
    std::string vbody, fbody;
    bool sawFragColor = false;

    // The vertex half names the attributes and sets the order of the varyings;
    // the fragment half may only read what that one wrote.
    for (int pass = 0; pass < 2; ++pass) {
        const std::string& src = pass == 0 ? vsrc : fsrc;
        std::string& body = pass == 0 ? vbody : fbody;
        size_t at = 0;
        while (at <= src.size()) {
            size_t eol = src.find('\n', at);
            if (eol == std::string::npos) eol = src.size();
            std::string line = src.substr(at, eol - at);
            while (!line.empty() && line.back() == '\r') line.pop_back();
            std::string ty, nm;
            bool consumed = false;
            if (nexaGlslIsPrecision(line)) {
                consumed = true;
            } else if (pass == 0 && (nexaGlslDecl(line, "attribute", &ty, &nm) ||
                                     nexaGlslDecl(line, "in", &ty, &nm))) {
                if (nexaGlslAttrLoc(nm) < 0) {
                    out.error = "a vertex shader is handed aPos, aCol and aUV and nothing else; "
                                "this one asks for " + nm;
                    return out;
                }
                attrs.push_back(Var{ ty, nm });
                consumed = true;
            } else if (nexaGlslDecl(line, "varying", &ty, &nm) ||
                       (pass == 0 && nexaGlslDecl(line, "out", &ty, &nm)) ||
                       (pass == 1 && nexaGlslDecl(line, "in", &ty, &nm))) {
                bool known = false;
                for (const Var& v : varys) if (v.name == nm) { known = true; break; }
                if (!known) {
                    if (pass == 1) {
                        out.error = "the fragment shader reads " + nm + ", which the vertex shader does not write";
                        return out;
                    }
                    varys.push_back(Var{ ty, nm });
                }
                consumed = true;
            } else if (nexaGlslDecl(line, "uniform", &ty, &nm)) {
                bool known = false;
                for (const Var& u : unis) if (u.name == nm) { known = true; break; }
                if (!known) unis.push_back(Var{ ty, nm });
                consumed = true;
            }
            if (!consumed) {
                body += line;
                body += '\n';
            }
            if (eol >= src.size()) break;
            at = eol + 1;
        }
    }
    if (fsrc.find("gl_FragColor") != std::string::npos) sawFragColor = true;

    // Slots for the author's own uniforms. uMVP, uTex and uTexOn are the
    // renderer's and are wired to what it sends; the rest get one float each of
    // the sixteen the renderer pushes, the last of which is spoken for.
    for (const Var& u : unis) {
        if (u.name == "uMVP" || u.name == "uTex" || u.name == "uTexOn") continue;
        if (u.type != "float") {
            out.error = "gfx3d.shader_set writes one number, so a custom uniform has to be a "
                        "float; " + u.name + " is a " + u.type;
            return out;
        }
        if (out.uniforms.size() >= 15) {
            out.error = "a shader may declare fifteen uniforms of its own; " + u.name + " is one too many";
            return out;
        }
        out.uniforms.push_back(u.name);
    }

    for (int tex = 0; tex < 2; ++tex) {
        std::string head = "#version 450\n";
        head += "layout(push_constant) uniform NexaPC { mat4 uMVP_; vec4 uUser[4]; } nexa;\n";
        head += "#define uMVP nexa.uMVP_\n";
        for (size_t i = 0; i < out.uniforms.size(); ++i) {
            static const char* comp = "xyzw";
            char buf[128];
            std::snprintf(buf, sizeof buf, "#define %s nexa.uUser[%u].%c\n",
                          out.uniforms[i].c_str(), (unsigned)(i / 4), comp[i % 4]);
            head += buf;
        }
        // uTexOn is the renderer saying whether a texture is bound. On the
        // untextured pipelines the answer cannot be yes, so it is a constant and
        // the branch it guards folds away.
        head += tex ? "#define uTexOn nexa.uUser[3].w\n" : "#define uTexOn 0.0\n";
        if (tex) {
            head += "#define texture2D(s, c) texture(s, c)\n";
        } else {
            head += "#define texture2D(s, c) vec4(1.0)\n";
            head += "#define texture(s, c) vec4(1.0)\n";
        }

        std::string vhead = head, fhead = head;
        // Only the fragment stage samples, so only it declares the sampler: a
        // vertex module that declares one demands a binding it never reads.
        if (tex) fhead += "layout(set = 0, binding = 0) uniform sampler2D uTex;\n";
        for (const Var& v : attrs) {
            const int loc = nexaGlslAttrLoc(v.name);
            char buf[160];
            if (loc == 2 && !tex) {
                // No uv attribute on the untextured pipelines, so references to
                // it resolve to nothing rather than to a missing input.
                std::snprintf(buf, sizeof buf, "#define %s %s(0.0)\n", v.name.c_str(), v.type.c_str());
            } else {
                std::snprintf(buf, sizeof buf, "layout(location = %d) in %s %s;\n",
                              loc, v.type.c_str(), v.name.c_str());
            }
            vhead += buf;
        }
        for (size_t i = 0; i < varys.size(); ++i) {
            char buf[160];
            std::snprintf(buf, sizeof buf, "layout(location = %u) out %s %s;\n",
                          (unsigned)i, varys[i].type.c_str(), varys[i].name.c_str());
            vhead += buf;
            std::snprintf(buf, sizeof buf, "layout(location = %u) in %s %s;\n",
                          (unsigned)i, varys[i].type.c_str(), varys[i].name.c_str());
            fhead += buf;
        }
        if (sawFragColor) {
            fhead += "layout(location = 0) out vec4 nexa_FragColor;\n";
            fhead += "#define gl_FragColor nexa_FragColor\n";
        }
        out.vert[tex] = vhead + vbody;
        out.frag[tex] = fhead + fbody;
    }
    return out;
}

static std::string nexaResolveShaderPath(const std::string& nxaPath, const std::string& rel) {
    if (rel.empty() || nexaPathExists(rel)) return rel;
    std::error_code ec;
    std::filesystem::path base = std::filesystem::path(nxaPath).parent_path();
    std::filesystem::path p = base / rel;
    if (std::filesystem::exists(p, ec)) return p.string();
    return rel;
}

// A SPIR-V compiler, for turning a program's GLSL into the .spv that Vulkan
// takes. glslangValidator is Khronos's and ships with the Vulkan SDK; glslc
// comes with shaderc and will do just as well. Returns the command to run, or
// empty when there is none to be had.
static std::string nexaFindSpirvCompiler() {
#ifdef _WIN32
    nexaRefreshWindowsToolPath();
#endif
    const char* names[] = { "glslangValidator", "glslc" };
    for (const char* n : names) {
        if (nexaCmdExists(n)) return n;
    }
#ifdef _WIN32
    // Not on PATH is the normal case rather than the exception: the installer
    // sets VULKAN_SDK and extends PATH for shells opened afterwards, so the
    // shell that just ran it -- and a build running in that shell -- sees
    // neither. Look where it actually puts things.
    {
        std::vector<std::pair<std::filesystem::path, int>> roots;
        if (const char* sdk = std::getenv("VULKAN_SDK")) {
            if (sdk[0]) {
                roots.emplace_back(std::filesystem::path(sdk) / "Bin", 0);
                roots.emplace_back(std::filesystem::path(sdk), 2);
            }
        }
        if (const char* sd = std::getenv("SystemDrive")) {
            if (sd[0]) roots.emplace_back(std::filesystem::path(std::string(sd) + "/VulkanSDK"), 2);
        }
        if (const char* pf = std::getenv("ProgramFiles")) {
            if (pf[0]) roots.emplace_back(std::filesystem::path(pf) / "VulkanSDK", 2);
        }
        if (const char* la = std::getenv("LOCALAPPDATA")) {
            if (la[0]) roots.emplace_back(std::filesystem::path(la) / "Microsoft" / "WinGet" / "Packages", 4);
        }
        for (const auto& r : roots) {
            for (const char* n : names) {
                // The bare name once the folder is on this process's PATH:
                // cmd resolves it when it runs the command, and a bare name
                // needs no quoting for a folder with a space in it.
                if (!nexaFindExeUnder(r.first, (std::string(n) + ".exe").c_str(), r.second).empty()) {
                    return n;
                }
            }
        }
    }
#endif
    return "";
}

static std::string nexaEnsureSpirvCompiler() {
    std::string have = nexaFindSpirvCompiler();
    if (!have.empty()) return have;
    std::cout << "[Nexa] This program loads a shader, and Vulkan takes SPIR-V rather than GLSL.\n";
    std::cout << "[Nexa] No SPIR-V compiler found (glslangValidator or glslc).\n";
    std::cout.flush();
    // Asked on every platform, because every platform's answer is to install
    // something -- and on Linux that is a sudo apt-get, which nobody should be
    // handed without being asked for it.
    const char* what =
        "This program calls gfx3d.shader, and the Vulkan renderer takes SPIR-V "
        "rather than GLSL.\n\nNexaC can compile the shaders for you, but it needs "
#ifdef _WIN32
        "glslangValidator, which comes with the Vulkan SDK.\n\nInstall it now? "
        "(winget: KhronosGroup.VulkanSDK)"
#else
        "glslangValidator.\n\nInstall it now? (glslang-tools)"
#endif
        "\n\nSay no and the build carries on -- the OpenGL 3.3 renderer compiles "
        "GLSL itself, and gfx3d.shader_error() will say so if the program ends up "
        "on Vulkan.";
    if (!nexaAskYesNo("NexaC - install a SPIR-V compiler?", what)) {
        std::cout << "[Nexa] Carrying on without one. Compile them yourself with:\n";
        std::cout << "[Nexa]   glslangValidator -V shader.vert -o shader.vert.spv\n";
        std::cout.flush();
        return "";
    }
#ifdef _WIN32
    // The return value is not the question here. The SDK installs
    // glslangValidator without putting it on PATH for a process that is
    // already running, so asking "is it on PATH now" answers no to an install
    // that worked -- which is how a build comes to offer the same install over
    // and over. Go and look for it instead.
    (void)nexaEnsureHostTool("glslangValidator", "KhronosGroup.VulkanSDK", nullptr);
    have = nexaFindSpirvCompiler();
    if (have.empty()) {
        std::cerr << "[Nexa] The Vulkan SDK did not install, or glslangValidator is not where\n";
        std::cerr << "[Nexa] NexaC looked. Open a new terminal and try again, or put the\n";
        std::cerr << "[Nexa] compiler's folder on PATH yourself.\n";
    }
    return have;
#else
    (void)nexaEnsureHostTool("glslangValidator", nullptr, "glslang-tools");
    have = nexaFindSpirvCompiler();
    if (have.empty()) {
        std::cerr << "[Nexa] Install glslang-tools (apt) or glslang (brew) for SPIR-V.\n";
    }
    return have;
#endif
}

// One stage. The .spv lands beside its source, which is where the runtime looks
// for it, so a program that ships its shaders ships these too.
//
// A shader that will not compile is the ordinary case of a typo, and the only
// person who can fix it needs what the compiler said. So its output is kept and
// printed on failure -- quiet on success, where there is nothing to read.
// std::rename will not replace an existing file everywhere, so the old one goes
// first. Both are ours and both sit beside the shader.
static bool nexaRenameOver(const std::string& from, const std::string& to) {
    if (from == to) return nexaPathExists(to);
    std::remove(to.c_str());
    if (std::rename(from.c_str(), to.c_str()) == 0) return true;
    // Across devices rename fails; copy instead.
    FILE* a = std::fopen(from.c_str(), "rb");
    if (!a) return false;
    FILE* b = std::fopen(to.c_str(), "wb");
    if (!b) { std::fclose(a); return false; }
    char buf[8192];
    size_t n;
    bool ok = true;
    while ((n = std::fread(buf, 1, sizeof buf, a)) > 0) {
        if (std::fwrite(buf, 1, n, b) != n) { ok = false; break; }
    }
    std::fclose(a);
    std::fclose(b);
    std::remove(from.c_str());
    return ok;
}

static bool nexaCompileOneSpirv(const std::string& tool, const std::string& src, int isVertex) {
    if (src.empty() || !nexaPathExists(src)) return false;
    const std::string out = src + ".spv";
    const std::string log = out + ".log";
    std::string cmd = tool;
    if (tool.find("glslc") != std::string::npos) {
        cmd += isVertex ? " -fshader-stage=vert" : " -fshader-stage=frag";
        cmd += " \"" + src + "\" -o \"" + out + "\"";
    } else {
        cmd += isVertex ? " -S vert" : " -S frag";
        cmd += " -V \"" + src + "\" -o \"" + out + "\"";
    }
    cmd += " > \"" + log + "\" 2>&1";
    const bool ok = std::system(cmd.c_str()) == 0 && nexaPathExists(out);
    if (!ok) {
        // glslangValidator names the file on its first line whether it failed or
        // not, so the whole thing goes out; it is short, and all of it matters.
        if (FILE* f = std::fopen(log.c_str(), "rb")) {
            std::cerr << "[Nexa] " << src << ":\n";
            char buf[512];
            size_t n;
            while ((n = std::fread(buf, 1, sizeof buf - 1, f)) > 0) {
                buf[n] = 0;
                std::cerr << buf;
            }
            std::cerr << "\n";
            std::fclose(f);
        }
    }
    std::remove(log.c_str());
    return ok;
}

// Asked for only when a program actually names shader files, and only once.
// The Vulkan SDK is what carries glslangValidator on Windows; apt and brew
// have it on its own.
// A stage whose source is in hand rather than on disk: the translated text has
// to reach the compiler as a file, so it is written beside the .spv it becomes
// and taken away again. Named for the output so two shaders cannot collide.
static bool nexaCompileSpirvText(const std::string& tool, const std::string& glsl,
                                 const std::string& out, int isVertex) {
    const std::string tmp = out + (isVertex ? ".vert" : ".frag");
    {
        FILE* f = std::fopen(tmp.c_str(), "wb");
        if (!f) return false;
        const size_t n = glsl.size();
        const bool ok = n == 0 || std::fwrite(glsl.data(), 1, n, f) == n;
        std::fclose(f);
        if (!ok) { std::remove(tmp.c_str()); return false; }
    }
    const bool ok = nexaCompileOneSpirv(tool, tmp, isVertex) && nexaRenameOver(tmp + ".spv", out);
    std::remove(tmp.c_str());
    return ok;
}


static std::string nexaBuildCompileCmd(
    const std::string& cxx,
    const std::string& targetFlags,
    const std::string& cppPath,
    const std::string& exePath,
    const std::string& opt,
    bool buildDll,
    bool buildShared,
    bool buildWin,
    bool modulesHasDll,
    bool noConsole,
    bool linkUser32,
    bool linkHttp,
    bool linkSockets,
    bool linkGfx,
    bool linkGfx3d,
    bool noExceptions,
    bool noRtti,
    bool debugBuild,
    const std::vector<std::string>& linkInputs
) {
    // Windows cmd.exe: do not wrap the compiler name in quotes unless it contains spaces;
    // "clang" combined with other quoted paths can confuse cmd's parser (error 123).
#ifdef _WIN32
    std::string cmd = cxx + targetFlags;
#else
    std::string cmd = "\"" + cxx + "\"" + targetFlags;
#endif
#ifdef __APPLE__
    // Cocoa backend is Objective-C++; -x must precede the generated .cpp path.
    // std/gfx3d opens its window the same way, so it needs the same treatment.
    if (linkGfx || linkGfx3d) cmd += " -x objective-c++ -fobjc-arc";
#endif
    cmd += " \"" + cppPath + "\" " + opt;
    if (cxx.find("clang") != std::string::npos) {
        // Generated C++ may intentionally carry extra grouping parentheses.
        cmd += " -Wno-parentheses-equality";
        // Forward decls for Nexa wrapper fns inherit `extern "C"` linkage but may
        // return std::string; clang emits a pedantic warning that doesn't matter
        // (the whole pipeline is clang->clang, not C interop).
        cmd += " -Wno-return-type-c-linkage";
        // Slim-runtime's __libcpp_verbose_abort sits in an EXPLICIT_ABI region
        // under a NAMESPACE_STD push that never applies to a function; clang
        // warns six times about the unused pragma attribute. Harmless, noisy.
        cmd += " -Wno-pragma-clang-attribute";
    }
#if defined(__aarch64__) || defined(__arm__)
    // ARM Linux makes a C char unsigned; a Nexa char is signed on every platform, so
    // '\x80' is -128 on a Raspberry Pi too. (Windows, macOS and x86 are signed already.)
    cmd += " -fsigned-char";
#endif
    // A Nexa int wraps on overflow (two's complement), on every platform. C++ leaves
    // signed overflow undefined, and an optimizer that assumes it never happens can
    // drop a check like `if (x < 0) x = -x;` after an overflowing multiply.
    cmd += " -fwrapv";
    // Size/perf: drop machinery the generated code provably never uses. RTTI is never emitted
    // by the transpiler; exceptions/unwind tables are only needed for try/catch, throw, std::stoi,
    // or inline_cpp. Stripping them removes .eh_frame and RTTI metadata (smaller, no perf cost).
    if (noRtti) {
        cmd += " -fno-rtti";
    }
    if (noExceptions) {
        cmd += " -fno-exceptions";
        // Unwind tables are what a debugger walks to produce a backtrace, so --debug keeps
        // them even when the program itself can never throw.
        if (!debugBuild) cmd += " -fno-unwind-tables -fno-asynchronous-unwind-tables";
    }
    if (debugBuild) {
        // Frame pointers make backtraces reliable even in frames the DWARF CFI does not cover.
        cmd += " -fno-omit-frame-pointer";
    } else {
        // Trim non-essential metadata from the object/binary (no runtime effect).
        // Skipped for --debug: constant merging folds distinct source-level objects together.
        cmd += " -fno-ident -fmerge-all-constants";
    }
    if (const char* nexaCxx = std::getenv("NEXA_CXXFLAGS")) {
        cmd += " ";
        cmd += nexaCxx;
    }
#ifdef _WIN32
    // Section splitting exists only to let the linker garbage-collect; --debug keeps every
    // section (and every symbol) so the debugger can map addresses back to source.
    if (!debugBuild) cmd += " -ffunction-sections -fdata-sections";
    if (buildDll || buildShared) {
        cmd += " -shared";
        // Match Linux: garbage-collect unused sections + strip symbols. MSVC-target clang
        // builds are uncommon here; if linking fails, use a MinGW/LLVM-MinGW toolchain.
        if (!debugBuild) cmd += " -Wl,--gc-sections -s";
        if (buildDll) {
            std::filesystem::path dllOut(exePath);
            std::filesystem::path libOut = dllOut;
            libOut.replace_extension(".lib");
            cmd += " -Wl,--out-implib,\"";
            cmd += libOut.string();
            cmd += "\"";
        }
    } else {
        // Which spelling of the subsystem flag depends on the linker, not the
        // platform. /SUBSYSTEM:CONSOLE is link.exe's, understood by lld-link
        // behind a Clang targeting MSVC. GNU ld -- which is what a MinGW g++ or
        // gcc drives -- has never heard of it and takes the token for an input
        // file: "cannot find /SUBSYSTEM:CONSOLE: No such file or directory",
        // before a line of the program is looked at. It wants --subsystem.
        //
        // Quoted in the MSVC form for cmd.exe, which otherwise splits an
        // unquoted /SUBSYSTEM into invalid paths (error 123).
        if (nexaIsGnuDriver(cxx)) {
            cmd += noConsole ? " -Wl,--subsystem,windows" : " -Wl,--subsystem,console";
        } else {
            cmd += noConsole ? " -Xlinker \"/SUBSYSTEM:WINDOWS\"" : " -Xlinker \"/SUBSYSTEM:CONSOLE\"";
        }
        // Fully static executables: avoid libgcc/libstdc++ (or mixed libc++) DLLs on machines
        // without the compiler's bin directory on PATH.
        cmd += " -static -static-libgcc -static-libstdc++";
        // Same as Linux: drop unreferenced object code from static libc++ and strip symbols
        // (ffunction/fdata sections were enabled above; without --gc-sections, .exe stays large).
        if (!debugBuild) cmd += " -Wl,--gc-sections -s";
    }
#elif defined(__APPLE__)
    // ld64 uses dead_strip instead of GNU ld's --gc-sections. Apple platforms
    // provide libc++ as a system library, so static libgcc/libstdc++ flags are invalid.
    if (!debugBuild) cmd += " -Wl,-dead_strip";
    if (buildDll || buildShared) {
        cmd += " -dynamiclib -fPIC";
    }
#else
    // Release: strip the symbol table and garbage-collect unreferenced sections.
    // --debug keeps both: `-s` would delete the very symbols gdb needs, and section GC
    // can drop code the debugger still has line entries for.
    if (!debugBuild) cmd += " -s -ffunction-sections -fdata-sections -Wl,--gc-sections";
    // Native ELF output (Linux exe or .so), not mingw-cross (PE) builds.
    const bool elfTarget = !buildWin && !buildDll;
    if (elfTarget) {
        // Page size: the linker's default is the largest page size the CPU's kernels use, and
        // a smaller one makes a binary that only loads on kernels with pages that small or
        // smaller. x86-64 keeps the default; aarch64 chooses 16KB below.
        // Release drops the build-id; debug asks for one outright. Merely not passing
        // --build-id=none is not enough: lld (and a plainly-configured GNU ld) emits no
        // build-id unless asked, and the build-id is how a debugger or symbol server pairs
        // a binary with separated debug info.
        cmd += debugBuild ? " -Wl,--build-id=sha1" : " -Wl,--build-id=none";
        // A library is recorded as needed only when something in the program uses it:
        // clang++ links libm into every C++ program, and hello world loaded it for nothing.
        cmd += " -Wl,--as-needed";
#if defined(__aarch64__)
        // GNU ld on aarch64 lays the RELRO region out for 64KB pages, padding every binary
        // to ~67KB (hello world included). 16KB pages keep RELRO and run on 4KB and 16KB
        // kernels -- every Raspberry Pi and most ARM distributions -- but not on the 64KB
        // kernels some ARM servers use: hello world 67KB -> 18KB. 4KB would not do: a binary
        // linked for 4KB pages segfaulted on the Pi 5's 16KB kernel before main.
        cmd += " -Wl,-z,max-page-size=16384 -Wl,-z,common-page-size=16384";
#endif
    }
    if (elfTarget && !buildShared) {
        // Self-contained w.r.t. the C++ toolchain runtime: embed libstdc++ and libgcc so the
        // binary does not require those to be installed on the target. Base system libraries
        // (libc, libm, the dynamic loader) stay dynamic since they exist on every Linux by
        // default. Programs that never touch the C++ runtime (e.g. only printf/puts) pull in
        // nothing extra and stay tiny; programs using std::string/exceptions embed only the
        // parts they use. Shared libraries (.so) are excluded: they load into a host process
        // and must share its libstdc++ to avoid duplicate-runtime issues.
        cmd += " -static-libstdc++ -static-libgcc";
        // nexapkg.json "relro": false. RELRO has the loader make the dynamic table and
        // the GOT read-only once it has filled them in, and needs the data after them to
        // start on a fresh page: up to a page of padding in the file (hello world 4,104
        // bytes with it, 1,344 without). Kept unless the project turns it off.
        if (nexaProjectRelro == "false") cmd += " -Wl,-z,norelro";
    }
    if (buildDll || buildShared) {
        cmd += " -shared -fPIC";
    } else if (buildWin && noConsole) {
        // mingw target: mark as GUI subsystem to suppress console window.
        cmd += " -Wl,--subsystem,windows";
    }
#endif
    if (buildWin && !buildDll && !buildShared) {
#ifndef _WIN32
        cmd += " -static -static-libgcc -static-libstdc++";
#endif
    }
#ifndef _WIN32
    // Cross-built Windows targets (mingw). The import libraries the host-Windows
    // branch above spells out are not linked by default here either, and the
    // Windows slice of std/network calls straight into them.
    if (buildWin) {
        if (linkHttp) cmd += " -lwinhttp";
        if (linkHttp || linkSockets) cmd += " -lws2_32";
    }
#endif
#ifdef _WIN32
    if (linkUser32 || linkGfx) {
        // std/os (MessageBoxA, GetConsoleWindow, …) and some inline_cpp; lld does not always pull it implicitly.
        cmd += " -luser32";
        // std/os audio (os.set_volume/get_volume/mute) uses the Core Audio COM API.
        cmd += " -lole32";
        // std/os brightness talks to WMI, whose strings and values are oleaut32's.
        cmd += " -loleaut32";
        // std/os open uses ShellExecuteA.
        cmd += " -lshell32";
    }
    if (linkGfx3d) {
        // The window is Win32 and the pixel format and buffer swap are GDI.
        // opengl32 is not linked: the runtime LoadLibrary's it, so a build
        // needs no import library and no SDK.
        cmd += " -luser32";
        cmd += " -lgdi32";
        // gfx3d.play and gfx3d.sound reach the same waveOut mixer std/gfx uses,
        // so the same library answers for it. Named unconditionally the way it
        // is for gfx: an unreferenced import library contributes no import, so
        // a program that draws a cube in silence pays nothing for it.
        cmd += " -lwinmm";
        // gfx3d.texture decodes through WIC, as gfx.image does; the same
        // argument makes these free for a program that loads no texture.
        cmd += " -lole32 -lwindowscodecs";
    }
    if (linkGfx) {
        cmd += " -lgdi32";
        cmd += " -lwindowscodecs";
        cmd += " -lcomdlg32";
        cmd += " -lwinmm";
    }
    if (linkHttp) {
        // http.* uses WinHTTP to call out (OS API; HTTPS via Schannel) and
        // Winsock to listen (http.localhost).
        cmd += " -lwinhttp";
    }
    if (linkHttp || linkSockets) {
        // Winsock: http.localhost's listening socket, and all of tcp.* / udp.*.
        cmd += " -lws2_32";
    }
#elif defined(__APPLE__)
    if (linkHttp) {
        cmd += " -framework CoreFoundation -framework CFNetwork";
    }
    if (linkGfx3d && !linkGfx) {
        // The window, the view and NSOpenGLPixelFormat are all AppKit. The GL
        // itself is dlopened out of the framework, so it is not linked.
        cmd += " -framework Cocoa";
        // And AudioQueue, for gfx3d.play -- the same mixer gfx.play uses. The
        // !linkGfx guard above is what keeps this from being named twice: the
        // gfx branch below already asks for it.
        cmd += " -framework AudioToolbox";
        // gfx3d.texture decodes with CGImageSource, as gfx.image does.
        cmd += " -framework ApplicationServices -framework ImageIO";
    }
    if (linkGfx) {
        // AudioToolbox is gfx.audio (AudioQueue); the rest is the window, the
        // dialogs and the image codecs.
        cmd += " -framework Cocoa -framework ApplicationServices -framework ImageIO";
        cmd += " -framework AudioToolbox";
    }
#else
    // http.* HTTPS dlopens system libssl and std/gfx audio dlopens libasound;
    // dlopen lives in libdl (a stub in glibc 2.34 and later, still needed by
    // older ones and by musl).
    if (linkHttp || linkGfx || linkGfx3d) {
        cmd += " -ldl";
    }
    if (linkGfx3d) {
        // The window is X11, and here X11 is the system's shared libX11, never
        // the copy std/gfx bakes in: GLX (dlopened with libGL) is built on the
        // shared one, and a Display* from a second, embedded Xlib is not one it
        // can use -- the window never opened. Any machine with GLX has libX11.so.
        // GL itself is dlopened, so libGL is never a build dependency.
        cmd += " -lX11";
    } else if (linkGfx) {
        const bool elfExe = !buildWin && !buildDll && !buildShared;
        // Unset (or "embed") is NexaC's own X11 client, compiled into the
        // program (include/X11WireRuntime.hpp): nothing to link and nothing to
        // install, where the static libX11 this used to bake in was 1.1MB of
        // every program. "system" in the project's nexapkg.json asks for the
        // shared libX11 instead, and a library always gets it.
        if (elfExe && nexaProjectX11 != "system") {
            cmd += " -DNEXA_X11_WIRE";
        } else {
            cmd += " -lX11";
            if (elfExe) cmd += " -lpthread -ldl";
        }
    }
#endif
    // Extra link inputs (--link): static archives (.a/.lib) are baked in, objects (.o) embedded,
    // shared libs (.so/.dll) linked dynamically. Placed after the main object so archive members
    // that satisfy references from the generated code are pulled in (correct GNU ld link order).
    for (const std::string& li : linkInputs) {
        cmd += " ";
        // Pass linker-style tokens (e.g. -lpthread, -L/path) verbatim; quote file paths.
        if (!li.empty() && li[0] == '-') cmd += li;
        else cmd += "\"" + li + "\"";
    }
    if (const char* nexaLd = std::getenv("NEXA_LDFLAGS")) {
        cmd += " ";
        cmd += nexaLd;
    }
    cmd += " -o \"" + exePath + "\"";
#if !defined(_WIN32) && !defined(__APPLE__)
    if (modulesHasDll && buildShared) cmd += " -ldl";
#endif
#ifndef _WIN32
    cmd += " 2>&1";
#endif
    return cmd;
}

// Build a static archive (.a / .lib) from the generated C++: compile to a relocatable object,
// then archive it. Objects are compiled -fPIC so the archive links cleanly into PIE executables.
// The program's C code (#include "lib.c", a C header's own functions): the files
// to hand the C compiler, each with the folder its #include "..." lines are read
// from. A unit whose text had to change is written beside the generated .cpp.
struct NexaCFile {
    std::string src, dir;
    std::string from;  // the user's file it was made from (src, unless it had to change)
    bool temp = false;
    bool cpp = false;
};
static std::vector<NexaCFile> nexaCFiles(const std::vector<nexa::Modules::CUnit>& units, const std::string& base) {
    std::vector<NexaCFile> out;
    for (size_t k = 0; k < units.size(); k++) {
        NexaCFile f;
        f.dir = std::filesystem::path(units[k].path).parent_path().string();
        f.src = units[k].path;
        f.from = units[k].path;
        f.cpp = units[k].cpp;
        if (!units[k].text.empty()) {
            f.src = base + ".c" + std::to_string(k) + ".c";
            f.temp = true;
            std::ofstream(f.src, std::ios::binary) << units[k].text;
        }
        out.push_back(f);
    }
    return out;
}

// Each compiled by the program's own compiler (-x c for C: clang++, g++ and em++
// all take it), with the program's target and optimization flags; C++ with its
// exception and RTTI settings too. The objects are added to objs, for the link.
// False when one does not compile; its errors are the compiler's, about the user's file.
static bool nexaCompileCFiles(const std::vector<NexaCFile>& files, const std::string& cxx,
                              const std::string& flags, const std::string& cxxFlags, const std::string& base,
                              std::vector<std::string>& objs) {
    for (size_t k = 0; k < files.size(); k++) {
        const std::string obj = base + ".c" + std::to_string(k) + ".o";
#ifdef _WIN32
        std::string cmd = cxx;
#else
        std::string cmd = "\"" + cxx + "\"";
#endif
        cmd += flags + (files[k].cpp ? cxxFlags + " -x c++" : std::string(" -x c")) + " -c \"" + files[k].src +
               "\" -I\"" + files[k].dir + "\" -o \"" + obj + "\"";
        if (const char* cf = std::getenv(files[k].cpp ? "NEXA_CXXFLAGS" : "NEXA_CFLAGS")) {
            cmd += " ";
            cmd += cf;
        }
        if (std::system(cmd.c_str()) != 0) {
            std::cerr << "[Nexa] Error: " << files[k].from
                      << (files[k].cpp ? " did not compile\n" : " did not compile as C\n");
            return false;
        }
        objs.push_back(obj);
    }
    return true;
}

static std::string nexaStaticLibCmd(
    const std::string& cxx,
    const std::string& cppPath,
    const std::string& objPath,
    const std::string& archivePath,
    const std::string& opt,
    bool noExceptions,
    bool noRtti,
    bool debugBuild
,
    const std::string& mode = "-c",       // -c an object, -S assembly, -S -emit-llvm LLVM IR
    const std::string& extraFlags = "",
    const std::string& arTool = ""       // the archiver, when the host's own is not the one
) {
#ifdef _WIN32
    std::string cmd = cxx;
#else
    std::string cmd = "\"" + cxx + "\"";
#endif
    cmd += " \"" + cppPath + "\" " + opt;
    if (cxx.find("clang") != std::string::npos) {
        cmd += " -Wno-parentheses-equality";
    }
    if (noRtti) cmd += " -fno-rtti";
    if (noExceptions) {
        cmd += " -fno-exceptions";
        if (!debugBuild) cmd += " -fno-unwind-tables -fno-asynchronous-unwind-tables";
    }
    if (debugBuild) cmd += " -fno-omit-frame-pointer";
    else cmd += " -fno-ident -fmerge-all-constants";
    cmd += " -ffunction-sections -fdata-sections -fPIC " + mode + extraFlags;
    if (const char* nexaCxx = std::getenv("NEXA_CXXFLAGS")) {
        cmd += " ";
        cmd += nexaCxx;
    }
    cmd += " -o \"" + objPath + "\"";
#ifndef _WIN32
    cmd += " 2>&1";
#endif
    // Archive the object. llvm-ar (ships with clang) and GNU ar both accept "rcs".
#ifdef _WIN32
    std::string ar = "llvm-ar";
#else
    std::string ar = "ar";
#endif
    if (!arTool.empty()) ar = arTool;
    if (archivePath.empty()) return cmd;  // --object, --assembly, --llvm-ir: the compile is the build
    cmd += " && " + ar + " rcs \"" + archivePath + "\" \"" + objPath + "\"";
    return cmd;
}

// Is this binary being run as the package manager? NexaC and nexapkg are the
// same executable under two names -- a symlink on Unix, a second copy on
// Windows -- and which one it is is decided by the name it was invoked by.
//
// This used to require twelve characters before it would consider the .exe
// form. "nexapkg.exe" is eleven. So on Windows the alias never dispatched
// once: typing nexapkg ran the compiler, which answered every package
// command by printing its own help, and `NexaC nexapkg <cmd>` was the only
// route that worked. Unix was unaffected -- the symlink has no extension and
// matched the first test.
static bool nexaInvokedAsNexapkg(std::string name) {
#ifdef _WIN32
    // Windows resolves a path case-insensitively, so the spelling that
    // reaches argv[0] is whatever the user typed: NEXAPKG.EXE is this
    // program too.
    for (char& c : name) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    const std::string ext = ".exe";
    if (name.size() > ext.size() &&
            name.compare(name.size() - ext.size(), ext.size(), ext) == 0) {
        name.resize(name.size() - ext.size());
    }
#endif
    return name == "nexapkg";
}

int main(int argc, char* argv[]) {
    // nexapkg: invoked as "nexapkg" or "nexapkg.exe" or "NexaC nexapkg <cmd>"
    std::string exe = argc >= 1 ? argv[0] : "";
    size_t lastSlash = exe.find_last_of("/\\");
    std::string exeName = (lastSlash != std::string::npos) ? exe.substr(lastSlash + 1) : exe;
    bool exeIsNexapkg = nexaInvokedAsNexapkg(exeName);
    bool argIsNexapkg = (argc >= 2 && std::string(argv[1]) == "nexapkg");
    if (exeIsNexapkg) {
        return nexa::pkg::run(argc, argv);
    }
    if (argIsNexapkg) {
        return nexa::pkg::run(argc - 1, argv + 1);
    }
    if (argc >= 2 && std::string(argv[1]) == "init") {
        std::string dir = (argc >= 3) ? argv[2] : "";
        return doInit(dir);
    }
    if (argc >= 2 && std::string(argv[1]) == "build") {
        std::string dir = (argc >= 3) ? argv[2] : "";
        return doBuild(dir);
    }
    if (argc >= 2 && std::string(argv[1]) == "upgrade") {
        return nexa::doUpgrade(argc, argv, getExePath(), NEXAC_VERSION);
    }

    std::string inputPath;
    std::string outputExe;
    std::string sourceCpp;
    bool sourceOnly = false;
    bool preserveNames = false;
    bool exportOwn = false;               // --export-own: a library keeps its packages' functions to itself
    bool optimizeSize = false;
    bool debugBuild = false;  // -g -O0, no stripping, implies --preserve-names
    bool buildDll = false;   // mingw -> .dll
    bool buildShared = false;  // clang++ -> .so
    bool buildStaticLib = false;  // -> .a (Linux) / .lib (Windows) static archive
    std::string emitKind;         // --object (.o), --assembly (.s), --llvm-ir (.ll): the compiler's own output
    bool buildWin = false;   // mingw -> .exe (cross-compile from Linux)
    bool buildWasm = false;  // em++ / WASI -> .js+.wasm or .wasm
    bool wasmSplit = false;  // --wasm-split: .html + .js + .wasm, not one baked .js
    bool noConsole = false;  // Windows GUI subsystem
    bool runAfterBuild = false;
    bool pendingSourceOut = false;
    std::string targetName;  // --target <name>: a platform installed with nexapkg
    std::vector<std::string> linkInputs;  // extra objects/archives/libs to link into the exe (--link)

    for (int i = 1; i < argc; i++) {
        std::string arg = argv[i];
        if (arg == "--help" || arg == "-h") {
            // One optional topic follows: NexaC --help std/gfx. Anything
            // after it is ignored, because --help answers and exits.
            std::string topic;
            if (i + 1 < argc) topic = argv[i + 1];
            return nexa::help::run(topic, NEXAC_VERSION);
        } else if (arg == "--version" || arg == "--v" || arg == "-v") {
            std::cout << "NexaC " << NEXAC_VERSION << "\n";
            return 0;
        } else if (arg == "-o") {
            if (i + 1 >= argc) {
                std::cerr << "[Nexa] Error: -o requires a filename\n";
                return 1;
            }
            std::string outPath = argv[++i];
            // -o foo.cpp -> emit C++ source (same as --source foo.cpp)
            if ((outPath.size() >= 4 && outPath.substr(outPath.size() - 4) == ".cpp") ||
                    (outPath.size() >= 3 && outPath.substr(outPath.size() - 3) == ".cc") ||
                    (outPath.size() >= 5 && outPath.substr(outPath.size() - 5) == ".cxx")) {
                sourceCpp = outPath;
                sourceOnly = true;
                pendingSourceOut = false;
            } else {
                outputExe = outPath;
            }
        } else if (arg == "--source") {
            pendingSourceOut = true;
        } else if (arg == "--preserve-names" || arg == "--p" || arg == "-p") {
            preserveNames = true;
        } else if (arg == "--small") {
            optimizeSize = true;
        } else if (arg == "--debug" || arg == "--g" || arg == "-g") {
            debugBuild = true;
        } else if (arg == "--dll") {
            buildDll = true;
        } else if (arg == "--shared") {
            buildShared = true;
        } else if (arg == "--static-lib" || arg == "--staticlib" || arg == "--lib" || arg == "--a") {
            buildStaticLib = true;
        } else if (arg == "--object" || arg == "--obj" || arg == "-c" || arg == "--assembly" || arg == "-S" ||
                   arg == "--llvm-ir" || arg == "--emit-llvm") {
            const std::string kind = (arg == "--object" || arg == "--obj" || arg == "-c") ? "object"
                                   : (arg == "--assembly" || arg == "-S") ? "assembly" : "llvm-ir";
            if (!emitKind.empty() && emitKind != kind) {
                std::cerr << "[Nexa] Error: --" << emitKind << " and --" << kind << " are two outputs; build one at a time\n";
                return 1;
            }
            emitKind = kind;
        } else if (arg == "--export-own") {
            exportOwn = true;
        } else if (arg == "--link") {
            if (i + 1 >= argc) {
                std::cerr << "[Nexa] Error: --link requires a file (e.g. --link libfoo.a)\n";
                return 1;
            }
            linkInputs.push_back(argv[++i]);
        } else if (arg == "--win" || arg == "--windows") {
            buildWin = true;
        } else if (arg == "--wasm" || arg == "--wasm32") {
            buildWasm = true;
        } else if (arg == "--wasm-split" || arg == "--split") {
            wasmSplit = true;
        } else if (arg == "--no-console") {
            noConsole = true;
        } else if (arg == "--run" || arg == "-r") {
            runAfterBuild = true;
        } else if (arg == "--target" || arg.rfind("--target=", 0) == 0) {
            if (arg == "--target") {
                if (i + 1 >= argc) {
                    std::cerr << "[Nexa] Error: --target needs a platform name (see: nexapkg target list)\n";
                    return 1;
                }
                targetName = argv[++i];
            } else {
                targetName = arg.substr(9);
            }
        } else if (arg[0] != '-') {
            if (pendingSourceOut) {
                sourceCpp = arg;
                sourceOnly = true;
                pendingSourceOut = false;
            } else {
                inputPath = arg;
            }
        }
    }

    if (pendingSourceOut) {
        std::cerr << "[Nexa] Error: --source requires an output .cpp path (options like --p may go before the path)\n";
        return 1;
    }

    // --debug wants the user's own function names in the symbol table; mangled names would make
    // `break my_fn` fail in the debugger. Checked before the flag-conflict errors below so those
    // messages describe what the user typed, not what --debug implied.
    if (debugBuild && optimizeSize) {
        std::cerr << "[Nexa] Error: --debug and --small are contradictory (--debug builds -g -O0 and keeps every symbol; --small optimizes for size and strips)\n";
        std::cerr << "[Nexa] Tip: pick one, or build twice: once with --debug to debug, once with --small to ship\n";
        return 1;
    }
    if (debugBuild) preserveNames = true;

    if (inputPath.empty()) {
        if (runAfterBuild) {
            std::string entry = findEntryFile(std::filesystem::current_path());
            if (!entry.empty()) inputPath = entry;
        }
        if (inputPath.empty()) {
            std::cerr << "Usage: NexaC init [dir]  |  NexaC build [dir]  |  NexaC upgrade\n";
            std::cerr << "       NexaC <file.nxa> [-o <exe>]  |  NexaC <file.nxa> --source <output.cpp>\n";
            std::cerr << "       NexaC <file.nxa> --run  |  NexaC --run (in project dir)\n";
            std::cerr << "Example: NexaC init  |  NexaC build  |  NexaC upgrade  |  NexaC --run\n";
            return 1;
        }
    }

    {
        std::filesystem::path inPath(inputPath);
        std::string ext = inPath.extension().string();
        for (char& c : ext) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        if (ext != ".nxa") {
            std::cerr << "[Nexa] Error: Input must be a .nxa file (got: " << inputPath << ")\n";
            std::cerr << "[Nexa] Tip: Rename your source to .nxa, then run: NexaC <file.nxa> [options]\n";
            return 1;
        }
    }

    // The project the source belongs to, if any: its nexapkg.json carries the
    // build settings. Read here, once the input is known to be a real .nxa, so
    // that a direct "NexaC src/main.nxa" inside a project builds the way the
    // project says rather than differently from "NexaC build".
    nexaLoadProjectSettings(inputPath);
    if (!nexaCheckProjectSettings()) return 1;

    if (runAfterBuild && (buildDll || buildShared || buildWin)) {
        std::cerr << "[Nexa] Error: --run cannot be used with --dll, --shared, or --win\n";
        return 1;
    }
    if (buildWasm && (buildDll || buildShared || buildWin || buildStaticLib)) {
        std::cerr << "[Nexa] Error: --wasm cannot be combined with --dll, --shared, --win, or --static-lib\n";
        return 1;
    }
    if (buildWasm && debugBuild) {
        // Deliberate: WASM debugging is a browser/DWARF-extension workflow (source maps, the
        // Chrome C/C++ DevTools extension), not the native gdb/lldb workflow --debug promises.
        // Rejecting is clearer than handing back a -g .wasm that no local debugger can attach to.
        std::cerr << "[Nexa] Error: --debug is not supported with --wasm (NexaC debug builds target native gdb/lldb)\n";
        std::cerr << "[Nexa] Tip: debug the same program natively (NexaC file.nxa --debug --run), then build --wasm to ship.\n";
        std::cerr << "[Nexa] Tip: for browser-side DWARF (em++ builds only), pass it through: NEXA_CXXFLAGS=\"-g\" NexaC file.nxa --wasm --p\n";
        return 1;
    }
    if (wasmSplit && !buildWasm) {
        std::cerr << "[Nexa] Error: --wasm-split only means anything with --wasm (it splits the WebAssembly output into .html + .js + .wasm)\n";
        return 1;
    }
    if (buildWasm && noConsole) {
        std::cerr << "[Nexa] Error: --no-console is only valid for native Windows executables, not --wasm\n";
        return 1;
    }
    if (buildDll && buildShared) {
        std::cerr << "[Nexa] Error: --dll and --shared are mutually exclusive\n";
        return 1;
    }
    if ((buildDll || buildShared) && buildWin) {
        std::cerr << "[Nexa] Error: --win cannot be used with --dll or --shared\n";
        return 1;
    }
    if (exportOwn && !buildDll && !buildShared && !buildStaticLib && emitKind.empty()) {
        std::cerr << "[Nexa] Error: --export-own says what a library exports; use it with --dll, --shared, --static-lib or --object\n";
        return 1;
    }
    if (noConsole && (buildDll || buildShared)) {
        std::cerr << "[Nexa] Error: --no-console is only valid for executables, not --dll/--shared\n";
        return 1;
    }
    if (noConsole && !buildWin) {
#ifndef _WIN32
        std::cerr << "[Nexa] Error: --no-console requires --win when compiling from non-Windows hosts\n";
        return 1;
#endif
    }
    if (!emitKind.empty()) {
        // --win and --target say which platform the object is for, so they go with it.
        const char* clash = buildDll ? "--dll" : buildShared ? "--shared" : buildStaticLib ? "--static-lib"
                          : buildWasm ? "--wasm" : runAfterBuild ? "--run"
                          : noConsole ? "--no-console" : !linkInputs.empty() ? "--link" : nullptr;
        if (clash) {
            std::cerr << "[Nexa] Error: --" << emitKind << " writes the compiler's own output, which " << clash
                      << " does not apply to\n";
            return 1;
        }
    }
    if (buildStaticLib && (buildDll || buildShared)) {
        std::cerr << "[Nexa] Error: --static-lib cannot be combined with --dll or --shared\n";
        return 1;
    }
    if (buildStaticLib && runAfterBuild) {
        std::cerr << "[Nexa] Error: --run cannot be used with --static-lib (a library is not executable)\n";
        return 1;
    }
    if (buildStaticLib && noConsole) {
        std::cerr << "[Nexa] Error: --no-console is only valid for executables, not --static-lib\n";
        return 1;
    }
    if (!linkInputs.empty() && buildStaticLib) {
        std::cerr << "[Nexa] Error: --link cannot be used with --static-lib (archives just bundle objects, they do not link)\n";
        return 1;
    }

    // nexapkg.json "libc": "musl": the program for this machine, built on musl instead
    // of the system's glibc -- static, so it runs on any Linux of its CPU. musl and
    // the C++ library over it are a target's (x86_64-linux, arm64-linux), so this is
    // that target's build, run here when --run asks.
    bool libcMusl = false;
    if (nexaProjectLibc == "musl" && targetName.empty() && !buildWin && !buildWasm) {
#if defined(__linux__)
        if (buildDll || buildShared) {
            std::cout << "[Nexa] Note: \"libc\": \"musl\" is for programs; this shared library is built on glibc, "
                         "like the programs that load it\n";
        } else {
#if defined(__x86_64__)
            targetName = "x86_64-linux";
#elif defined(__aarch64__)
            targetName = "arm64-linux";
#else
            std::cerr << "[Nexa] Error: nexapkg.json \"libc\": \"musl\" has no target for this CPU yet "
                         "(x86-64 and arm64 have one)\n";
            return 1;
#endif
            libcMusl = true;
        }
#else
        std::cout << "[Nexa] Note: \"libc\": \"musl\" is for Linux programs; this one is built on "
#if defined(_WIN32)
                     "Windows' own C library (a Linux one: add \"x86_64-linux\" to \"targets\")\n";
#else
                     "this system's C library\n";
#endif
#endif
    }

    // --target is for platforms installed as packages. Everything about it that
    // can be wrong is found here, before a line of the program is read.
    const bool buildTarget = !targetName.empty();
    nexa::target::Spec targetSpec;
    if (buildTarget) {
        if (nexa::target::isBuiltinName(targetName)) {
            const bool web = targetName.rfind("wasm", 0) == 0 || targetName == "web" || targetName == "browser";
            std::cerr << "[Nexa] Error: " << targetName << " is built into NexaC, so it needs no --target\n";
            std::cerr << "[Nexa] Tip: --target is only for platforms installed with nexapkg (nexapkg target list)."
                      << (web ? " For the browser, use --wasm." : "") << "\n";
            return 1;
        }
        if (!nexa::target::isInstalled(targetName) && libcMusl) {
            std::cerr << "[Nexa] Error: nexapkg.json says \"libc\": \"musl\", which comes with the " << targetName
                      << " target, and it is not installed\n";
            std::cerr << "[Nexa] Tip: nexapkg target install " << targetName << "\n";
            return 1;
        }
        if (!nexa::target::isInstalled(targetName)) {
            std::cerr << "[Nexa] Error: no target named '" << targetName << "' is installed\n";
            std::cerr << "[Nexa] Tip: nexapkg target install " << targetName << "\n";
            std::vector<std::string> have = nexa::target::installedNames();
            if (!have.empty()) {
                std::cerr << "[Nexa] Installed:";
                for (const std::string& n : have) std::cerr << " " << n;
                std::cerr << "\n";
            }
            return 1;
        }
        try {
            targetSpec = nexa::target::load(targetName);
        } catch (const std::exception& e) {
            std::cerr << "[Nexa] Error: the " << targetName << " target is damaged: " << e.what() << "\n";
            std::cerr << "[Nexa] Tip: reinstall it with: nexapkg target install " << targetName << " --force\n";
            return 1;
        }
        if (buildDll || buildShared) {
            std::cerr << "[Nexa] Error: a shared library (" << (buildDll ? "--dll" : "--shared") << ") for "
                      << targetName << " is not supported yet\n";
            std::cerr << "[Nexa] Tip: --static-lib and --object build for it: NexaC file.nxa --target "
                      << targetName << " --static-lib\n";
            return 1;
        }
        if (buildWasm || buildWin || noConsole) {
            std::cerr << "[Nexa] Error: --target builds for " << targetName
                      << " and cannot be combined with --wasm, --win or --no-console\n";
            return 1;
        }
        if (runAfterBuild && !libcMusl) {
            std::cerr << "[Nexa] Error: --run cannot run a program built for " << targetName << " on this machine\n";
            std::cerr << "[Nexa] Tip: build it (NexaC file.nxa --target " << targetName
                      << "), then copy the result to the machine it is for\n";
            return 1;
        }
        // Linux is the only platform slice a target can ask for today. A
        // target for some other kind of OS needs this NexaC to learn to emit
        // one, which is a compiler change and not a package.
        if (targetSpec.os != "linux") {
            std::cerr << "[Nexa] Error: the " << targetName << " target wants code for '" << targetSpec.os
                      << "', and this NexaC can only build targets for 'linux'\n";
            return 1;
        }
    }

    WasmTool wasmTool;
    if (buildWasm && !sourceOnly) {
        if (!nexaEnsureWasmTool(wasmTool)) return 1;
    }

    std::string cppPath;
    std::string exePath;
    // A static library is a .lib for Windows and a .a for everything else -- the
    // platform it is built for, which --win and --target name, not this machine.
#ifdef _WIN32
    const bool libForWindows = !buildTarget;
#else
    const bool libForWindows = buildWin;
#endif
    // --run normally builds to a temp file and deletes it afterwards. A debug build exists to be
    // inspected, so --debug --run keeps the binary at its normal output path instead.
    bool useTempExe = runAfterBuild && !debugBuild;

    if (sourceOnly) {
        cppPath = sourceCpp;
        exePath = "";
    } else {
        std::string pidStr;
#ifdef _WIN32
        pidStr = std::to_string(GetCurrentProcessId());
#else
        pidStr = std::to_string(getpid());
#endif
        cppPath = (std::filesystem::temp_directory_path() / ("neaxc_" + pidStr + ".cpp")).string();
        if (useTempExe) {
            exePath = (std::filesystem::temp_directory_path() / ("neaxc_" + pidStr)).string();
            if (buildWasm) {
                exePath += (wasmTool.kind == WasmKind::Emscripten) ? ".js" : ".wasm";
            } else {
#ifdef _WIN32
                exePath += ".exe";
#endif
            }
        } else if (outputExe.empty()) {
            exePath = inputPath;
            if (exePath.size() >= 4 && exePath.substr(exePath.size() - 4) == ".nxa") {
                exePath = exePath.substr(0, exePath.size() - 4);
            } else {
                exePath += "_out";
            }
            if (buildWasm) {
                exePath += (wasmTool.kind == WasmKind::Emscripten) ? ".js" : ".wasm";
            } else if (buildDll) {
                exePath += ".dll";
            } else if (buildShared) {
#ifdef __APPLE__
                exePath += ".dylib";
#else
                exePath += ".so";
#endif
            } else if (buildStaticLib) {
                exePath += libForWindows ? ".lib" : ".a";
            } else if (!emitKind.empty()) {
                exePath += emitKind == "object" ? ".o" : emitKind == "assembly" ? ".s" : ".ll";
            } else if (buildWin) {
                exePath += ".exe";
            }
        } else {
            exePath = outputExe;
            if (buildDll && (exePath.size() < 4 || exePath.substr(exePath.size() - 4) != ".dll")) {
                exePath += ".dll";
            } else if (buildShared
#ifdef __APPLE__
                       && (exePath.size() < 6 || exePath.substr(exePath.size() - 6) != ".dylib")) {
                exePath += ".dylib";
#else
                       && (exePath.size() < 3 || exePath.substr(exePath.size() - 3) != ".so")) {
                exePath += ".so";
#endif
            } else if (buildStaticLib) {
                if (libForWindows) {
                    if (exePath.size() < 4 || exePath.substr(exePath.size() - 4) != ".lib") exePath += ".lib";
                } else if (exePath.size() < 2 || exePath.substr(exePath.size() - 2) != ".a") {
                    exePath += ".a";
                }
            }
            // -o names the file; one with no extension gets the kind's own.
            if (!emitKind.empty() && std::filesystem::path(exePath).extension().empty()) {
                exePath += emitKind == "object" ? ".o" : emitKind == "assembly" ? ".s" : ".ll";
            }
            if (buildWin && !buildStaticLib && emitKind.empty() &&
                (exePath.size() < 4 || exePath.substr(exePath.size() - 4) != ".exe")) {
                exePath += ".exe";
            }
#ifdef _WIN32
            else if (!buildDll && !buildShared && !buildStaticLib && emitKind.empty() && !buildWasm && !buildTarget &&
                     (exePath.size() < 4 || exePath.substr(exePath.size() - 4) != ".exe")) {
                exePath += ".exe";
            }
#endif
            if (buildWasm) {
                std::string ext = std::filesystem::path(exePath).extension().string();
                for (char& c : ext) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                if (ext.empty()) {
                    exePath += (wasmTool.kind == WasmKind::Emscripten) ? ".js" : ".wasm";
                }
            }
            // -o out/app names a folder that may not be there yet (a fresh
            // checkout of a project whose "output" is in one): the linker
            // cannot make it, so NexaC does.
            std::error_code mkEc;
            const std::filesystem::path outDir = std::filesystem::path(exePath).parent_path();
            if (!outDir.empty()) std::filesystem::create_directories(outDir, mkEc);
        }
        if (debugBuild) {
            // DWARF line entries name the file that was compiled, so a debugger can only show
            // source if that file still exists. Release builds transpile into a temp .cpp and
            // delete it; debug builds put it next to the binary and keep it.
            cppPath = exePath + ".debug.cpp";
        }
    }

    std::ifstream in(inputPath);
    if (!in) {
        std::cerr << "[Nexa] Error: Cannot open " << inputPath << "\n";
        return 1;
    }
    std::stringstream buf;
    buf << in.rdbuf();
    std::string source = buf.str();
    in.close();
#ifdef _WIN32
    // nul.nxa, con.nxa, com1.nxa: Windows opens the device of that name, whatever
    // the extension, and the program reads as empty -- "No fn main() found".
    if (source.empty()) {
        std::string stem = std::filesystem::path(inputPath).stem().string();
        for (char& ch : stem) ch = (char)std::tolower((unsigned char)ch);
        static const std::set<std::string> devices = {
            "con", "prn", "aux", "nul", "com1", "com2", "com3", "com4", "com5", "com6", "com7",
            "com8", "com9", "lpt1", "lpt2", "lpt3", "lpt4", "lpt5", "lpt6", "lpt7", "lpt8", "lpt9"};
        if (devices.count(stem)) {
            std::cerr << "[Nexa] Error: " << inputPath << ": '" << stem
                      << "' names a Windows device, so a file called that cannot be read; rename the file\n";
            return 1;
        }
    }
#endif

    try {
        std::cout << "[Nexa] Parsing...\n";

        std::string absInputPath = std::filesystem::absolute(std::filesystem::path(inputPath)).string();

        nexa::Lexer lexer(source, absInputPath);
        std::vector<nexa::Token> tokens = lexer.tokenize();

        nexa::Modules modules;
        std::set<std::string> includedFiles;
        includedFiles.insert(absInputPath);  // prevent main from being included (circular)
        // Files the build reads besides the .nxa ones, for "NexaC build" to watch.
        std::vector<std::string> buildInputs = linkInputs;
        std::vector<std::string> packagePaths;
        {
            namespace fs = std::filesystem;
            fs::path inputDir = fs::path(absInputPath).parent_path();
            packagePaths.push_back((inputDir / ".nexa" / "packages").string());
            // The project's own packages, for a source file in a folder below it (src/main.nxa).
            if (!nexaProjectDir.empty() && fs::path(nexaProjectDir) != inputDir) {
                packagePaths.push_back((fs::path(nexaProjectDir) / ".nexa" / "packages").string());
            }
        }
        const char* home = std::getenv("HOME");
        if (!home) home = std::getenv("USERPROFILE");
        if (home) packagePaths.push_back(std::string(home) + "/.nexa/packages");
        // #if _WIN32, __linux__, __aarch64__ ...: the macros of the target being built for.
        nexa::NexaMacroCache macroCache;
        // A Nexa size_t is 64 bits on every platform; on a 32-bit one (wasm32, mips32 ...)
        // C++'s std::size_t is not, so the transpiler spells it unsigned long long there.
        bool sizeT32 = false;
        {
#if defined(__x86_64__) || defined(_M_X64)
            const std::string hostArch = "x86_64";
#elif defined(__aarch64__) || defined(_M_ARM64)
            const std::string hostArch = "aarch64";
#elif defined(__i386__) || defined(_M_IX86)
            const std::string hostArch = "i686";
#elif defined(__arm__)
            const std::string hostArch = "arm";
#else
            const std::string hostArch = "unknown";
#endif
            std::string triple;
            if (buildTarget) triple = targetSpec.triple;
            else if (buildWasm) triple = "wasm32-wasi";
            else if (buildWin) triple = "x86_64-w64-mingw32";
            else if (nexa::hostCppTarget() == nexa::CppTarget::Windows) triple = hostArch + "-w64-windows";
            else if (nexa::hostCppTarget() == nexa::CppTarget::Darwin) triple = hostArch + "-apple-darwin";
            else triple = hostArch + "-linux-gnu";
            macroCache.predefined = nexa::nexaPredefinedMacros(triple);
            const std::string arch = triple.substr(0, triple.find('-'));
            sizeT32 = arch != "unknown" && arch.find("64") == std::string::npos;
        }
        nexa::Parser parser(std::move(tokens), modules, absInputPath, &includedFiles, &packagePaths, "", nullptr,
                            nullptr, &macroCache);
        std::vector<nexa::AstNode> ast = parser.parse();

        std::cout << "[Nexa] Transpiling...\n";

        bool isLib = buildDll || buildShared || buildStaticLib;
        bool hasMain = false;
        for (const nexa::AstNode& n : ast) {
            if (n.type == nexa::AstNode::Type::MainFunction) { hasMain = true; break; }
        }
        // An object (or its assembly, or IR) of a program keeps its main, to be linked into an
        // executable; of a file with no main, it is a library's: each fn exported by its C name.
        if (!emitKind.empty() && !hasMain) isLib = true;
        if (!isLib) {
            if (!hasMain) {
                if (!modules.cMains().empty()) {
                    const std::string f = modules.cMains().begin()->first;
                    throw std::runtime_error("No fn main() found: the program's main is Nexa's. A C file's own main is "
                                             "called from it, as " + f + ".main():\n    fn main() {\n        " + f +
                                             ".main();\n    }");
                }
                throw std::runtime_error("No fn main() found: an executable needs exactly one fn main() (library builds --dll/--shared/--static-lib do not)");
            }
        }
        nexa::CppTarget cppTarget = nexa::hostCppTarget();
        if (buildWasm) cppTarget = nexa::CppTarget::Wasm;
        else if (buildWin) cppTarget = nexa::CppTarget::Windows;
        else if (buildTarget) cppTarget = nexa::CppTarget::Linux;
        // Debug builds map the generated C++ back to the .nxa source with `#line` directives, so a
        // debugger steps through what the user wrote. The generated file is named absolutely in the
        // snap-back directives for the same reason absInputPath is: a debugger launched from another
        // directory still resolves both.
        std::string absCppPath = cppPath.empty()
            ? cppPath
            : std::filesystem::absolute(std::filesystem::path(cppPath)).string();
        // inline_cpp! names the program's variables and functions as written, so a program
        // with any keeps them (it changes the C++ names only; the binary is the same).
        // try / catch / throw are emitted as NexaC's own errors where it can see every path
        // one takes. When the C++ shows it could not (a test inside a lambda), the program is
        // transpiled again with C++ exceptions -- from a copy of the tree, because a
        // transpile changes the one it is given.
        std::vector<nexa::AstNode> astForExceptions;
        if (nexa::Transpiler::astUsesThrow(ast)) astForExceptions = ast;
        auto transpiler = std::make_unique<nexa::Transpiler>(ast, modules, preserveNames || isLib || modules.hasInlineCpp(), isLib, cppTarget,
                                    debugBuild, absCppPath);  // library: preserve + export C names
        transpiler->setSizeT32(sizeT32);
        transpiler->setExportOwn(exportOwn, ast);
        // Name the source file the way parse errors do -- a transpile-stage
        // complaint is still about the program the user handed us.
        std::string cpp;
        try {
            try {
                cpp = transpiler->transpile();
            } catch (const std::runtime_error&) {
                if (!transpiler->restoreUncalled()) throw;
                nexa::Transpiler whole(ast, modules, true, isLib, cppTarget, debugBuild, absCppPath);
                whole.setSizeT32(sizeT32);
                whole.transpile();
                throw;
            }
            if (transpiler->ownErrorsRejected()) {
                transpiler = std::make_unique<nexa::Transpiler>(astForExceptions, modules,
                                    preserveNames || isLib || modules.hasInlineCpp(), isLib, cppTarget,
                                    debugBuild, absCppPath);
                transpiler->setSizeT32(sizeT32);
                transpiler->setExportOwn(exportOwn, astForExceptions);
                transpiler->setOwnErrors(false);
                cpp = transpiler->transpile();
            }
        } catch (const std::runtime_error& e) {
            const std::string msg = e.what();
            if (msg.find(absInputPath) == std::string::npos) {
                throw std::runtime_error(absInputPath + ": " + msg);
            }
            throw;
        }

        // Decide which C++ machinery the generated code can safely omit. Exceptions/unwind tables
        // are only needed for try/catch, throw, or inline_cpp. Result.value() throws only when
        // the program is built with exceptions (otherwise it reports the error and aborts), and
        // io.to_int parses with strtol, so neither needs them. RTTI is never emitted by the
        // transpiler, so it is dropped unless inline_cpp is present.
        const nexa::Modules::CppUsage& usage = transpiler->cppUsage();
        // A program that names its shader files gets them compiled for Vulkan,
        // because nothing compiles GLSL at runtime there. The OpenGL renderer
        // needs none of this -- its driver does the compiling -- so a failure
        // here is a warning and not the end of the build.
        // A program that asked for OpenGL has nothing to compile here, and
        // nothing to install: that driver compiles GLSL itself, at run time.
        // Only a program that names Vulkan in the source needs SPIR-V. The
        // default window is legacy OpenGL, and a renderer name built at run
        // time is not treated as Vulkan.
        // Vulkan is the Windows renderer: nexa_vk14 is behind _WIN32 from top to
        // bottom, so a wasm build or a cross-build for Linux cannot reach it, and
        // a .spv would be dead weight even if one could be made.
        const bool vulkanOnTarget = cppTarget == nexa::CppTarget::Windows;
        const bool mayBeVulkan = vulkanOnTarget && usage.gfx3dMayUseVulkan;
        if (modules.hasGfx3d() && !usage.gfx3dShaderFiles.empty() && mayBeVulkan) {
            // Per pair, because the two halves are translated together: the
            // vertex shader sets the order of the varyings and the fragment
            // shader may only read what it wrote. A path already naming a .spv
            // is left alone, and so is one that is not on disk -- a file written
            // later, or simply a wrong path, and neither is a reason to go
            // asking for a compiler to be installed.
            struct Pair { std::string v, f; };
            struct Stage { std::string path; int isVertex; };
            std::vector<Pair> todo;
            std::vector<Stage> loose;
            for (const auto& pair : usage.gfx3dShaderFiles) {
                const std::string v = nexaResolveShaderPath(inputPath, pair.first);
                const std::string f = nexaResolveShaderPath(inputPath, pair.second);
                buildInputs.push_back(v);
                buildInputs.push_back(f);
                if (!nexaPathExists(v) || !nexaPathExists(f)) continue;
                if (nexaHasExt(v, ".spv") || nexaHasExt(f, ".spv")) {
                    // Half compiled already: translating needs both halves, so
                    // the other one is compiled as written instead.
                    loose.push_back(Stage{ v, 1 });
                    loose.push_back(Stage{ f, 0 });
                    continue;
                }
                bool seen = false;
                for (const Pair& t : todo) if (t.v == v && t.f == f) { seen = true; break; }
                if (!seen) todo.push_back(Pair{ v, f });
            }
            if (!todo.empty() || !loose.empty()) {
                const std::string spirv = nexaEnsureSpirvCompiler();
                if (!spirv.empty()) {
                    int made = 0, failed = 0;
                    for (const Pair& t : todo) {
                        const std::string vsrc = nexaReadWholeFile(t.v);
                        const std::string fsrc = nexaReadWholeFile(t.f);
                        if (vsrc.empty() || fsrc.empty()) { failed++; continue; }
                        NexaShaderXlate x = nexaTranslateShaderForVulkan(vsrc, fsrc);
                        if (!x.error.empty()) {
                            std::cerr << "[Nexa] " << t.v << ": " << x.error << "\n";
                            failed++;
                            continue;
                        }
                        // Four files for a translated pair, two for one already
                        // written as Vulkan GLSL: the untextured pipelines and
                        // the textured ones cannot share a module, since one has
                        // a sampler and a uv the other has no way to supply.
                        bool ok = nexaCompileSpirvText(spirv, x.vert[0], t.v + ".spv", 1) &&
                                  nexaCompileSpirvText(spirv, x.frag[0], t.f + ".spv", 0);
                        if (ok && !x.verbatim) {
                            ok = nexaCompileSpirvText(spirv, x.vert[1], t.v + ".tex.spv", 1) &&
                                 nexaCompileSpirvText(spirv, x.frag[1], t.f + ".tex.spv", 0);
                        }
                        if (ok) made++;
                        else failed++;
                    }
                    for (const Stage& st : loose) {
                        if (nexaHasExt(st.path, ".spv")) continue;
                        if (nexaCompileOneSpirv(spirv, st.path, st.isVertex)) made++;
                        else failed++;
                    }
                    if (made > 0) {
                        std::cout << "[Nexa] Compiled " << made << " shader pair(s) to .spv for Vulkan.\n";
                    }
                    if (failed > 0) {
                        std::cout << "[Nexa] Warning: " << failed << " shader pair(s) would not compile to"
                                     " SPIR-V; they will still work on the OpenGL 3.3 renderer.\n";
                    }
                    std::cout.flush();
                }
            }
        }
        // A custom shader needs a renderer that has one. The default window is
        // legacy OpenGL, which has nothing to replace, so the program is told
        // here rather than only at run time. This is not an offer to install
        // the Vulkan SDK: Vulkan is used only when the program names it.
        // Only on Windows, where both renderers exist. A wasm build draws with
        // WebGL and a Linux one with OpenGL.
        if (modules.hasGfx3d() && usage.gfx3dShader && !usage.gfx3dRendererAsked &&
            vulkanOnTarget) {
            const std::string msg =
                "This program calls gfx3d.shader without naming a renderer.\n\n"
                "The default window is legacy OpenGL, which has no shader to replace. "
                "Ask for one before gfx3d.open:\n\n"
                "  gfx3d.renderer(\"opengl 3.3\");";
            std::cout << "[Nexa] Warning: gfx3d.shader with no renderer named. The default is\n";
            std::cout << "[Nexa] legacy OpenGL; custom shaders need gfx3d.renderer(\"opengl 3.3\") first.\n";
            std::cout.flush();
            // The popup only where a person is watching: nexaAlert's Windows half
            // is a modal MessageBox with MB_SETFOREGROUND, and in a build script or
            // a test run it would take the focus and wait for a click that never comes.
            if (nexaStdinIsTerminal()) {
                nexaAlert("NexaC - custom shaders need OpenGL 3.3", msg.c_str());
            } else {
                std::cerr << "[Nexa] " << msg << "\n";
            }
        }
        const bool noExceptions = !usage.exceptions && !modules.inlineCppNeedsCxxRuntime();
        const bool noRtti = !modules.inlineCppNeedsCxxRuntime();

        // What the target can and cannot do is the package's to say, and a
        // program that asks for more is refused by name here -- not left to
        // fail at link time against a library that was never built.
        if (buildTarget) {
            std::string missing;
            for (const std::string& m : modules.enabledModules()) {
                if (m.rfind("std/", 0) != 0) continue;
                if (std::find(targetSpec.modules.begin(), targetSpec.modules.end(), m) == targetSpec.modules.end()) {
                    missing += (missing.empty() ? "" : ", ") + m;
                }
            }
            if (!missing.empty()) {
                std::string have;
                for (const std::string& m : targetSpec.modules) have += (have.empty() ? "" : ", ") + m;
                throw std::runtime_error(absInputPath + ": the " + targetSpec.name + " target does not support " +
                                         missing + " (it supports: " + (have.empty() ? "no std modules" : have) + ")");
            }
            if (!noExceptions && !targetSpec.exceptions) {
                throw std::runtime_error(absInputPath + ": this program needs C++ exceptions -- try/catch, throw "
                                         "and inline_cpp use them -- and the " + targetSpec.name +
                                         " target is built without them");
            }
        }

        // A Windows or Linux executable that cannot throw links without the exception runtime
        // (see kNexaSlimRuntime). --source shows the program's own translation, so it is left
        // out there; --debug keeps the stock runtime a debugger expects. macOS links libc++ as
        // a system library, so it never carried the cost.
        // A program that throws gets kNexaSlimExceptRuntime instead -- unless it carries C++ of
        // its own (inline_cpp, a C/C++ header), which may name the demangler or a terminate
        // handler itself.
        const bool slimTarget = !sourceOnly && !debugBuild && !isLib && !buildWasm && !buildTarget &&
                                (cppTarget == nexa::CppTarget::Windows || cppTarget == nexa::CppTarget::Linux) &&
                                std::getenv("NEXA_NO_SLIM") == nullptr;
        const bool slimExcept = !noExceptions && !modules.hasInlineCpp() && !modules.hasCppHeader();
        if (slimTarget && (noExceptions || slimExcept)) {
            // std::to_string is rewritten only on Windows, where libc++ keeps it in the
            // prebuilt object the slimming avoids. libstdc++'s is header code already, and a
            // wrapper around it measured 14% slower on string building (it was outlined).
            const bool win = cppTarget == nexa::CppTarget::Windows;
            std::string slim = noExceptions ? kNexaSlimRuntime : kNexaSlimExceptRuntime;
            // The wide string is instantiated here whole -- every member, compiled and
            // optimised -- which is a large part of every build's time. Only WinHTTP,
            // std::filesystem's paths and the odd wide file API use it; a program that
            // names none of them has nothing that could reach the library's copy.
            if (cpp.find("wstring") == std::string::npos && cpp.find("basic_string<wchar_t") == std::string::npos &&
                cpp.find("filesystem") == std::string::npos) {
                std::string kept;
                size_t at = 0;
                while (at < slim.size()) {
                    size_t nl = slim.find('\n', at);
                    const size_t end = nl == std::string::npos ? slim.size() : nl + 1;
                    const std::string line = slim.substr(at, end - at);
                    if (line.find("basic_string<wchar_t>") == std::string::npos) kept += line;
                    at = end;
                }
                slim = kept;
            }
            cpp = slim +
                  (win ? std::string(kNexaToStringHelpers) + nexaRewriteToString(cpp) : cpp);
        }

        std::ofstream out(cppPath);
        if (!out) {
            std::cerr << "[Nexa] Error: Cannot write " << cppPath << "\n";
            return 1;
        }
        out << cpp;
        out.close();

        if (sourceOnly) {
            std::cout << "[Nexa] Source written to " << cppPath << "\n";
            return 0;
        }

        if (buildTarget) {
            std::cout << "[Nexa] Compiling for " << targetSpec.name << " with clang...\n";
            nexa::target::BuildOptions bo;
            bo.opt = debugBuild ? "-O0" : (optimizeSize ? "-Os" : "-O2");
            bo.debug = debugBuild;
            bo.exceptions = !noExceptions;
            bo.relro = nexaProjectRelro != "false";
            bo.rtti = !noRtti;
            if (usage.asmIntel && (targetSpec.triple.rfind("x86_64", 0) == 0 || targetSpec.triple.rfind("i386", 0) == 0 ||
                                   targetSpec.triple.rfind("i686", 0) == 0)) {
                bo.extraFlags.push_back("-masm=intel");
            }
            for (const std::string& m : modules.enabledModules()) bo.modules.push_back(m);
            for (const std::string& f : linkInputs) bo.linkInputs.push_back(std::filesystem::absolute(f).generic_string());
            if (!modules.cUnits().empty() && !emitKind.empty()) {
                std::remove(cppPath.c_str());
                std::cerr << "[Nexa] Error: a program that includes C or C++ source files is more than one object; "
                             "build it as a static library (--static-lib) instead of --"
                          << emitKind << "\n";
                return 1;
            }
            const std::vector<NexaCFile> cFiles = nexaCFiles(modules.cUnits(), cppPath);
            for (const NexaCFile& f : cFiles) bo.cFiles.push_back({f.src, f.dir, f.cpp});
            struct NexaRemoveTemps {
                const std::vector<NexaCFile>& files;
                ~NexaRemoveTemps() { for (const NexaCFile& f : files) if (f.temp) std::remove(f.src.c_str()); }
            } nexaRemoveCTemps{cFiles};
            try {
                if (buildStaticLib) nexa::target::buildArchive(targetSpec, cppPath, exePath, bo);
                else if (!emitKind.empty()) nexa::target::buildObject(targetSpec, cppPath, exePath, bo, emitKind);
                else nexa::target::buildProgram(targetSpec, cppPath, exePath, bo);
            } catch (...) {
                if (!debugBuild) std::remove(cppPath.c_str());
                throw;
            }
            if (!debugBuild) std::remove(cppPath.c_str());
            buildInputs.push_back((targetSpec.dir / "target.json").string());
            nexaWriteBuildDeps(exePath, includedFiles, buildInputs);
            const char* what = buildStaticLib ? "Static library: " : emitKind == "object" ? "Object file: "
                             : emitKind == "assembly" ? "Assembly: " : emitKind == "llvm-ir" ? "LLVM IR: " : "";
            if (libcMusl) {
                if (!runAfterBuild || debugBuild) std::cout << "[Nexa] Build successful! " << what << exePath << " (musl)\n";
            } else {
                std::cout << "[Nexa] Build successful! " << what << exePath << " (for " << targetSpec.name << ")\n";
            }
#ifndef _WIN32
            if (runAfterBuild && libcMusl) {
                std::cout.flush();
                std::string runTarget = exePath;
                if (runTarget.find('/') == std::string::npos) runTarget = "./" + runTarget;
                const int runRet = std::system(("\"" + runTarget + "\"").c_str());
                if (!debugBuild) std::remove(exePath.c_str());
                return WIFEXITED(runRet) ? WEXITSTATUS(runRet) : 127;
            }
#endif
            return 0;
        }

        // An Emscripten build writes two things from one -o: the loader and the
        // page that includes it. The name given here is the loader's, so a name
        // that is plainly one of the other two has to be moved aside.
        //
        // ".html" especially, because asking for a page by name is the obvious
        // thing to do. Left alone, the page was written over the loader -- one
        // file that included itself as its own script, and a build that said it
        // had succeeded. The name is kept for the page, which is what was meant,
        // and the loader becomes the .js beside it.
        std::string wasmOut = exePath;
        if (buildWasm && wasmTool.kind == WasmKind::Emscripten &&
            (nexaHasExt(exePath, ".wasm") || nexaHasExt(exePath, ".html") || nexaHasExt(exePath, ".htm"))) {
            wasmOut = std::filesystem::path(exePath).replace_extension(".js").string();
        }
        // A page has no datagram socket -- there is no browser API that opens
        // one, so unlike http.* there is nothing to route udp.* through. Say so
        // here, where the program can still be changed, rather than handing
        // back a .wasm whose every send silently returns 0.
        if (buildWasm && (usage.asm_ || usage.asmIntel)) {
            std::remove(cppPath.c_str());
            std::cerr << "[Nexa] Error: inline_asm! has no WebAssembly form: WASM runs no machine code of its own.\n";
            return 1;
        }
        if (buildWasm && modules.hasUdp() && usage.udp) {
            std::remove(cppPath.c_str());
            std::cerr << "[Nexa] Error: udp.* is not available on WASM (a page has no datagram socket).\n";
            std::cerr << "[Nexa] Tip: http.* works on wasm through the browser's fetch; tcp.* and udp.* do not.\n";
            return 1;
        }
        if (buildWasm && wasmTool.kind == WasmKind::Wasi) {
            if (modules.hasHttp() && usage.http) {
                std::remove(cppPath.c_str());
                std::cerr << "[Nexa] Error: std/http on WASM requires Emscripten (em++). Install the emsdk and retry --wasm.\n";
                return 1;
            }
            if (modules.hasThread() && usage.thread) {
                std::remove(cppPath.c_str());
                std::cerr << "[Nexa] Error: std/thread on WASM requires Emscripten (em++ -pthread). Install the emsdk and retry --wasm.\n";
                return 1;
            }
            if (modules.hasGfx() && usage.gfx) {
                std::remove(cppPath.c_str());
                std::cerr << "[Nexa] Error: std/gfx on WASM requires Emscripten (em++). Install the emsdk and retry --wasm.\n";
                return 1;
            }
        }

        std::string cxx;
        std::string targetFlags;
        if (buildWasm) {
            const char* kindName = (wasmTool.kind == WasmKind::Emscripten) ? "Emscripten" : "WASI";
            std::cout << "[Nexa] Compiling with " << nexaCxxDisplayName(wasmTool.cxx)
                      << " (" << kindName << " WASM)...\n";
        } else if (buildDll) {
#ifdef _WIN32
            cxx = "clang++";
#else
            cxx = findWindowsCxx();
            if (cxx.empty()) {
                std::cerr << "[Nexa] Error: clang++ or mingw-w64 required for --dll. Install: apt install clang mingw-w64\n";
                return 1;
            }
            if (cxx.find("clang") != std::string::npos) {
                targetFlags = " -target x86_64-w64-mingw32";
            }
#endif
            std::cout << "[Nexa] Compiling with " << nexaCxxDisplayName(cxx) << " (Windows DLL)...\n";
        } else if (buildShared) {
#ifdef _WIN32
            cxx = "clang++";
#else
            cxx = findUnixCxxNative();
            if (cxx.empty()) {
                std::cerr << "[Nexa] Error: No C++ compiler found (clang++ or g++). Install one (e.g. `make install-deps`) or set NEXA_CXX.\n";
                return 1;
            }
#endif
            std::cout << "[Nexa] Compiling with " << nexaCxxDisplayName(cxx) << " (shared library)...\n";
        } else if ((buildStaticLib || !emitKind.empty()) && buildWin) {
#ifdef _WIN32
            cxx = findWindowsCxxNative();
#else
            cxx = findWindowsCxx();
            if (!cxx.empty() && cxx.find("clang") != std::string::npos) targetFlags = " -target x86_64-w64-mingw32";
#endif
            if (cxx.empty()) {
                std::cerr << "[Nexa] Error: clang++ or mingw-w64 required for --win. Install: apt install clang mingw-w64\n";
                return 1;
            }
            std::cout << "[Nexa] Compiling with " << nexaCxxDisplayName(cxx) << " (Windows "
                      << (buildStaticLib ? "static library" : emitKind == "object" ? "object file"
                          : emitKind == "assembly" ? "assembly" : "LLVM IR") << ")...\n";
        } else if (buildStaticLib || !emitKind.empty()) {
#ifdef _WIN32
            cxx = findWindowsCxxNative();
            if (cxx.empty()) {
                std::cerr << "[Nexa] Error: No C++ compiler found. Install clang (LLVM) or MinGW (g++/gcc).\n";
                return 1;
            }
#else
            cxx = findUnixCxxNative();
            if (cxx.empty()) {
                std::cerr << "[Nexa] Error: No C++ compiler found (clang++ or g++). Install one (e.g. `make install-deps`) or set NEXA_CXX.\n";
                return 1;
            }
#endif
            std::cout << "[Nexa] Compiling with " << nexaCxxDisplayName(cxx) << " ("
                      << (buildStaticLib ? "static library" : emitKind == "object" ? "object file"
                          : emitKind == "assembly" ? "assembly" : "LLVM IR") << ")...\n";
        } else if (buildWin) {
#ifdef _WIN32
            cxx = "clang++";
            std::cout << "[Nexa] Compiling with clang++ (Windows exe)...\n";
#else
            cxx = findWindowsCxx();
            if (cxx.empty()) {
                std::cerr << "[Nexa] Error: clang++ or mingw-w64 required for --win. Install: apt install clang mingw-w64\n";
                return 1;
            }
            if (cxx.find("clang") != std::string::npos) {
                targetFlags = " -target x86_64-w64-mingw32";
            }
            std::cout << "[Nexa] Compiling with " << nexaCxxDisplayName(cxx) << " (Windows exe)...\n";
#endif
        } else {
#ifdef _WIN32
            cxx = findWindowsCxxNative();
            if (cxx.empty()) {
                std::cerr << "[Nexa] Error: No C++ compiler found. Install clang (LLVM) or MinGW (g++/gcc).\n";
                std::cerr << "  - LLVM: https://releases.llvm.org/\n";
                std::cerr << "  - MinGW: https://www.mingw-w64.org/ or use MSYS2: msys2.org\n";
                return 1;
            }
            std::cout << "[Nexa] Compiling with " << nexaCxxDisplayName(cxx) << "...\n";
#else
            cxx = findUnixCxxNative();
            if (cxx.empty()) {
                std::cerr << "[Nexa] Error: No C++ compiler found (clang++ or g++). Install one (e.g. `make install-deps`) or set NEXA_CXX.\n";
                return 1;
            }
            std::cout << "[Nexa] Compiling with " << nexaCxxDisplayName(cxx) << "...\n";
#endif
        }

        std::cout.flush();  // ensure [Nexa] lines appear before child compiler output (e.g. when stdout is redirected)
        // Sanitizers instrument the whole program and need their runtime in the final link, so
        // they are for executables only: an instrumented .so/.dll/.a would force every host
        // process that loads it to be instrumented too.
        const bool sanitizeThisBuild = debugBuild && !buildDll && !buildShared && !buildStaticLib;
        NexaSanitizer sanitizer = NexaSanitizer::None;
        if (sanitizeThisBuild) {
            sanitizer = nexaProbeSanitizer(cxx, targetFlags);
            if (sanitizer != NexaSanitizer::AddressUndefined) {
                std::cout << "[Nexa] Note: " << nexaCxxDisplayName(cxx)
                          << " cannot link AddressSanitizer here; falling back to "
                          << nexaSanitizerLabel(sanitizer) << ".\n";
            }
        }
        // Shared libraries (.dll / .so): default to -Os; use --small for exes, or NEXA_CXXFLAGS=-O2
        // if you need speed on a specific library.
        std::string opt = (optimizeSize || buildDll || buildShared) ? "-Os" : "-O2";
        if (debugBuild) {
            opt = "-g -O0";
            std::string san = nexaSanitizerFlags(sanitizer);
            if (!san.empty()) opt += " " + san;
            std::cout << "[Nexa] Debug build: -g -O0, symbols kept, checks: "
                      << (sanitizeThisBuild ? nexaSanitizerLabel(sanitizer)
                                            : "none (library builds are not instrumented)") << "\n";
            std::cout.flush();
        }
        // C files the program includes: compiled as C, linked in like --link objects.
        std::vector<NexaCFile> cFiles;
        std::vector<std::string> cObjs;
        if (!modules.cUnits().empty()) {
            if (!emitKind.empty()) {
                std::remove(cppPath.c_str());
                std::cerr << "[Nexa] Error: a program that includes C or C++ source files is more than one object; "
                             "build it as a static library (--static-lib) instead of --"
                          << emitKind << "\n";
                return 1;
            }
            cFiles = nexaCFiles(modules.cUnits(), cppPath);
            std::string cflags = targetFlags + " " + opt;
#ifndef _WIN32
            if (buildShared || buildStaticLib) cflags += " -fPIC";
#endif
            const std::string cxxflags = std::string(noExceptions ? " -fno-exceptions" : "") + (noRtti ? " -fno-rtti" : "");
            const bool ok = nexaCompileCFiles(cFiles, buildWasm ? wasmTool.cxx : cxx, cflags, cxxflags, cppPath, cObjs);
            for (const NexaCFile& f : cFiles) if (f.temp) std::remove(f.src.c_str());
            if (!ok) {
                for (const std::string& o : cObjs) std::remove(o.c_str());
                std::remove(cppPath.c_str());
                return 1;
            }
            for (const std::string& o : cObjs) linkInputs.push_back(o);
        }
        // The C objects are this build's own, gone when it is.
        struct NexaRemoveAll {
            std::vector<std::string>& files;
            ~NexaRemoveAll() { for (const std::string& f : files) std::remove(f.c_str()); }
        } nexaRemoveCObjs{cObjs};
        const bool linkUser32 = modules.hasOs() || modules.hasInlineCpp();
        // std/network is one include for three protocols, so what a program
        // links has to follow what it calls rather than what it included: a
        // program that only speaks udp has no business pulling in WinHTTP or
        // CFNetwork. The runtime for a protocol nobody calls is not emitted
        // either, so there was never anything for those libraries to satisfy.
        const bool linkHttp = modules.hasHttp() && usage.http;
        const bool linkSockets = (modules.hasTcp() && usage.tcp) || (modules.hasUdp() && usage.udp) ||
                                 (modules.hasTcp() && usage.upnp) || (modules.hasOs() && usage.osLocalIp);
        const bool linkGfx = modules.hasGfx() && usage.gfx;
        const bool linkGfx3d = modules.hasGfx3d() && usage.gfx3d;

        if (buildWasm) {
            // WASI has no .js loader and no page: it emits a bare module for a
            // wasmtime-style host. There is nothing there to split, so asking
            // is a mistake worth naming rather than a flag to ignore.
            if (wasmSplit && wasmTool.kind != WasmKind::Emscripten) {
                std::cerr << "[Nexa] Error: --wasm-split needs Emscripten; the WASI toolchain emits a bare .wasm with no .js loader to split\n";
                std::cerr << "[Nexa] Tip: install Emscripten (NexaC offers to), or set NEXA_WASM_CXX to an em++.\n";
                return 1;
            }
            const bool singleFile = (wasmTool.kind == WasmKind::Emscripten) && !wasmSplit;
            // --small is -Oz on wasm: Emscripten's -Os keeps more of its loader.
            const std::string wasmOpt = (optimizeSize && !debugBuild) ? "-Oz" : opt;
            const bool closure = !debugBuild && !modules.hasInlineCpp() &&
                                 !modules.hasCppHeader() && linkInputs.empty();
            // The page has no disk: the files nexapkg.json lists as assets go
            // inside it. WASI has a disk of its own (the host lends it
            // directories), so there they are read where they are.
            std::string assetFlags;
            if (!nexaProjectAssets.empty()) {
                if (wasmTool.kind == WasmKind::Emscripten) {
                    assetFlags = nexaAssetEmbedFlags();
                    for (const std::string& a : nexaAssetFiles()) buildInputs.push_back(a);
                } else {
                    std::cout << "[Nexa] Note: the assets in nexapkg.json are not embedded in a WASI module; "
                                 "give the host the directory (wasmtime --dir .)\n";
                }
            }
            // A program that writes to stderr keeps its output in order (kNexaWasmOrderLib).
            std::string orderLib;
            if (wasmTool.kind == WasmKind::Emscripten && cpp.find("stderr") != std::string::npos) {
                orderLib = cppPath + ".order.js";
                std::ofstream lo(orderLib, std::ios::binary);
                lo << kNexaWasmOrderLib;
                if (!lo) orderLib.clear();
            }
            std::string cmd = nexaWasmCompileCmd(wasmTool, cppPath, wasmOut, wasmOpt, noExceptions, noRtti,
                linkHttp, modules.hasThread() && usage.thread,
                linkGfx, linkGfx3d, singleFile, modules.hasTime() && usage.timeSleep, closure, linkInputs,
                assetFlags, orderLib);
            int ret = std::system(cmd.c_str());
            // --small is -Oz, and -Oz is not always the smaller: it came out larger for one
            // program in twelve (by up to 5KB). The one-file build is made at -O2 too, quietly,
            // and the smaller kept. A split build's loader names its .wasm, so it stays as made.
            if (ret == 0 && singleFile && wasmOpt == "-Oz") {
                std::filesystem::path ap(wasmOut);
                ap.replace_filename(ap.stem().string() + ".nexa-o2" + ap.extension().string());
                const std::string alt = ap.string();
                std::string c2 = nexaWasmCompileCmd(wasmTool, cppPath, alt, "-O2", noExceptions, noRtti,
                    linkHttp, modules.hasThread() && usage.thread,
                    linkGfx, linkGfx3d, singleFile, modules.hasTime() && usage.timeSleep, closure, linkInputs,
                    assetFlags, orderLib);
#ifdef _WIN32
                c2 += " >nul 2>&1";
#else
                c2 += " >/dev/null 2>&1";
#endif
                std::error_code ec;
                if (std::system(c2.c_str()) == 0 && std::filesystem::exists(alt, ec) &&
                    std::filesystem::file_size(alt, ec) < std::filesystem::file_size(wasmOut, ec)) {
                    std::filesystem::remove(wasmOut, ec);
                    std::filesystem::rename(alt, wasmOut, ec);
                }
                std::filesystem::remove(alt, ec);
            }
            std::remove(cppPath.c_str());
            if (!orderLib.empty()) std::remove(orderLib.c_str());
            if (ret != 0) {
                std::cerr << "[Nexa] Compilation failed.\n";
                return 1;
            }
            nexaWriteBuildDeps(exePath, includedFiles, buildInputs);
            std::cout << "[Nexa] Build successful!\n";
            std::filesystem::path wasmHtmlPath;
            if (wasmTool.kind == WasmKind::Emscripten) {
                // A .js loader is something a page includes, not something a
                // person opens, so every Emscripten build gets a page. Which
                // shell depends on what the program draws with.
                std::filesystem::path jsPath(wasmOut);
                wasmHtmlPath = jsPath;
                wasmHtmlPath.replace_extension(".html");
                // Both drawing modules render into a canvas; everything else
                // gets the console page.
                const bool wantsCanvas = (modules.hasGfx() && usage.gfx)
                                      || (modules.hasGfx3d() && usage.gfx3d);
                if (!nexaWriteWasmHtml(wasmHtmlPath, jsPath.filename().string(), wantsCanvas)) {
                    std::cerr << "[Nexa] Error: Cannot write " << wasmHtmlPath.string() << "\n";
                    return 1;
                }
                std::cout << "[Nexa] Page: " << wasmHtmlPath.string() << "\n";
                std::cout << "[Nexa] Loader: " << wasmOut << "\n";
                if (singleFile) {
                    std::cout << "[Nexa] Open the .html in a browser (the .js embeds the .wasm, so file:// works).\n";
                } else {
                    std::cout << "[Nexa] Module: "
                              << std::filesystem::path(wasmOut).replace_extension(".wasm").string() << "\n";
                    std::cout << "[Nexa] Serve all three from one directory: a separate .wasm is fetched, and a\n";
                    std::cout << "[Nexa] browser will not fetch it over file:// -- use http:// (python -m http.server).\n";
                }
                std::cout << "[Nexa] Or run the loader directly: node \"" << wasmOut << "\"\n";
            } else {
                std::cout << "[Nexa] Module: " << wasmOut << "\n";
                std::cout << "[Nexa] Run: wasmtime \"" << wasmOut << "\"\n";
            }
            std::cout.flush();
            if (runAfterBuild) {
                int runRet = runWasmOutput(wasmOut, wasmTool.kind);
                std::remove(wasmOut.c_str());
                if (wasmTool.kind == WasmKind::Emscripten) {
                    // The page always exists; the sibling .wasm only when the
                    // build was split. Removing one that is not there is a
                    // no-op, so both are named unconditionally.
                    if (!wasmHtmlPath.empty()) std::remove(wasmHtmlPath.string().c_str());
                    std::remove(std::filesystem::path(wasmOut).replace_extension(".wasm").string().c_str());
                }
#ifdef _WIN32
                return runRet;
#else
                return WIFEXITED(runRet) ? WEXITSTATUS(runRet) : 127;
#endif
            }
            return 0;
        }

        // inline_asm! in Intel syntax on x86: clang prints operands bare (eax) only under
        // -masm=intel, and its assembler takes nothing else in Intel syntax. GCC needs no
        // flag -- the program switches it into Intel and back around each block.
#if defined(__x86_64__) || defined(__i386__) || defined(_M_X64) || defined(_M_IX86)
        const bool hostX86 = true;
#else
        const bool hostX86 = false;
#endif
        const bool asmIntelFlag = usage.asmIntel && (hostX86 || buildWin) && cxx.find("clang") != std::string::npos;
        if (asmIntelFlag) targetFlags += " -masm=intel";

        // A Windows archive made on Linux: the host's GNU ar may not read a COFF
        // object's symbols, so the archiver that comes with the cross compiler.
        std::string crossAr;
#ifndef _WIN32
        if (buildWin && buildStaticLib) {
            const std::string mingwAr = "x86_64-w64-mingw32-ar";
            crossAr = nexaProgramOnPath(mingwAr) || !nexaProgramOnPath("llvm-ar") ? mingwAr : std::string("llvm-ar");
        }
#endif
        if (buildStaticLib) {
            std::string objPath = cppPath.substr(0, cppPath.size() - 4) + ".o";
            std::remove(exePath.c_str());  // rcs adds to an archive that is there
            std::string cmd = nexaStaticLibCmd(cxx, cppPath, objPath, exePath, opt, noExceptions, noRtti, debugBuild,
                                               "-c", targetFlags, crossAr);
            int ret = std::system(cmd.c_str());
            if (ret == 0 && !cObjs.empty()) {
#ifdef _WIN32
                std::string arc = crossAr.empty() ? std::string("llvm-ar") : crossAr;
#else
                std::string arc = crossAr.empty() ? std::string("ar") : crossAr;
#endif
                arc += " rcs \"" + exePath + "\"";
                for (const std::string& o : cObjs) arc += " \"" + o + "\"";
                ret = std::system(arc.c_str());
            }
            if (!debugBuild) std::remove(cppPath.c_str());  // debug: the archive's DWARF points at it
            std::remove(objPath.c_str());
            if (ret != 0) {
                std::cerr << "[Nexa] Static library build failed.\n";
                return 1;
            }
            nexaWriteBuildDeps(exePath, includedFiles, buildInputs);
            std::cout << "[Nexa] Build successful! Static library: " << exePath << "\n";
            std::cout << "[Nexa] Link it into an executable with: NexaC <main.nxa> --link \"" << exePath << "\" -o <exe>\n";
            std::cout << "[Nexa] Call its exported functions from main via inline_cpp (declare 'extern \"C\" ...').\n";
            return 0;
        }

        // --object / --assembly / --llvm-ir: the compiler's own output, written where -o says,
        // with no link. Built as the static library's object is, so it is the same code.
        if (!emitKind.empty()) {
            if (emitKind == "llvm-ir" && cxx.find("clang") == std::string::npos) {
                std::remove(cppPath.c_str());
                std::cerr << "[Nexa] Error: --llvm-ir needs clang, which writes LLVM IR; " << nexaCxxDisplayName(cxx)
                          << " does not (set NEXA_CXX to a clang++)\n";
                return 1;
            }
            const std::string mode = emitKind == "object" ? "-c" : emitKind == "assembly" ? "-S" : "-S -emit-llvm";
            std::string cmd = nexaStaticLibCmd(cxx, cppPath, exePath, "", opt, noExceptions, noRtti, debugBuild, mode,
                                               targetFlags);
            int ret = std::system(cmd.c_str());
            if (!debugBuild) std::remove(cppPath.c_str());  // debug: the object's DWARF points at it
            if (ret != 0) {
                std::cerr << "[Nexa] Build failed.\n";
                return 1;
            }
            nexaWriteBuildDeps(exePath, includedFiles, buildInputs);
            const char* what = emitKind == "object" ? "Object file" : emitKind == "assembly" ? "Assembly" : "LLVM IR";
            std::cout << "[Nexa] Build successful! " << what << ": " << exePath << "\n";
            if (emitKind == "object" && hasMain) {
                std::cout << "[Nexa] It holds the program's main: link it with your own linker, e.g. "
                          << nexaCxxDisplayName(cxx) << " \"" << exePath << "\" -static -o <exe>\n";
            } else if (emitKind == "object") {
                std::cout << "[Nexa] Link it into a program with: NexaC <main.nxa> --link \"" << exePath
                          << "\" -o <exe> (declare each fn there with extern fn)\n";
            }
            return 0;
        }

        // A precompiled header for the standard headers every slim build opens with. Parsing
        // <string> and <charconv> was most of a small program's build (0.65 s of hello
        // world's 1.5 s); loaded from a PCH it is a few milliseconds. Built once per
        // compiler, flags and header set -- by the very command the program is built with,
        // since clang refuses a PCH made with different options -- and kept in
        // ~/.nexa/cache/pch. clang only (gcc's .gch works differently). --link inputs are left
        // out of the header's command: they are for the linker, and the header build would try
        // to compile them. Anything that goes wrong costs nothing but the saving: no PCH, or
        // one clang rejects, and the build is the one it always was.
        // A library has no slim runtime, but the same standard headers in front, after the
        // NEXA_EXPORT macro, which they do not look at.
        const bool pchLibrary = (buildDll || buildShared) && !sourceOnly && !debugBuild && !buildWasm && !buildTarget &&
                                (cppTarget == nexa::CppTarget::Windows || cppTarget == nexa::CppTarget::Linux);
        const std::vector<std::string> noLinkInputs;
        // The PCH for optimization flags o (and everything else this build has): its
        // -include-pch flag and file, or "" when there is none to be had.
        auto pchFor = [&](const std::string& o, std::string& file) -> std::string {
            std::string flag;
            if ((slimTarget || pchLibrary) && cxx.find("clang") != std::string::npos &&
                std::getenv("NEXA_NO_PCH") == nullptr) {
                std::string hdr;
                size_t at = 0;
                if (pchLibrary) {
                    // NEXA_EXPORT comes first: one #define, as written for a known target.
                    if (cpp.compare(0, 20, "#define NEXA_EXPORT ") != 0) at = cpp.size();
                    else at = cpp.find('\n') + 1;
                }
                while (at < cpp.size() && (cpp.compare(at, 10, "#include <") == 0 || (pchLibrary && cpp[at] == '\n'))) {
                    const size_t nl = cpp.find('\n', at);
                    if (nl == std::string::npos) break;
                    if (nl > at) hdr += cpp.substr(at, nl - at + 1);
                    at = nl + 1;
                }
                if (!hdr.empty()) {
                    const std::string hflags = targetFlags + " -x c++-header -Wno-unused-command-line-argument";
                    const std::string probe = nexaCompileOnly(nexaBuildCompileCmd(cxx, hflags, "@", "@", o, buildDll, buildShared, buildWin, modules.hasDll(), noConsole, linkUser32, linkHttp, linkSockets, linkGfx, linkGfx3d, noExceptions, noRtti, debugBuild, noLinkInputs));
                    unsigned long long h = 1469598103934665603ULL;  // FNV-1a over what the PCH depends on
                    for (char c : probe + "\n" + hdr + "\n" + NEXAC_VERSION) { h ^= (unsigned char)c; h *= 1099511628211ULL; }
                    char name[32];
                    std::snprintf(name, sizeof name, "%016llx", h);
                    std::error_code ec;
                    const std::filesystem::path dir = std::filesystem::path(nexa::pkg::getHome()) / ".nexa" / "cache" / "pch";
                    const std::filesystem::path hpath = dir / (std::string(name) + ".hpp");
                    const std::filesystem::path ppath = dir / (std::string(name) + ".pch");
                    if (!std::filesystem::exists(ppath, ec)) {
                        std::filesystem::create_directories(dir, ec);
                        { std::ofstream hf(hpath, std::ios::binary); hf << hdr; }
                        // Written beside the final name and moved into place, so a build running
                        // alongside never reads half a PCH.
                        const std::filesystem::path tmp = dir / (std::string(name) + "." + std::filesystem::path(cppPath).stem().string() + ".tmp");
                        std::string pcmd = nexaCompileOnly(nexaBuildCompileCmd(cxx, hflags, hpath.string(), tmp.string(), o, buildDll, buildShared, buildWin, modules.hasDll(), noConsole, linkUser32, linkHttp, linkSockets, linkGfx, linkGfx3d, noExceptions, noRtti, debugBuild, noLinkInputs));
                        if (std::getenv("NEXA_PCH_DEBUG")) {
                            std::cout << "[Nexa] PCH: " << pcmd << "\n";
                            std::cout.flush();
                        } else {
    #ifdef _WIN32
                            pcmd += " >nul 2>&1";
    #else
                            pcmd += " >/dev/null 2>&1";
    #endif
                        }
                        if (std::system(pcmd.c_str()) == 0) std::filesystem::rename(tmp, ppath, ec);
                        std::filesystem::remove(tmp, ec);
                    }
                    if (std::filesystem::exists(ppath, ec)) {
                        file = ppath.string();
                        flag = " -include-pch \"" + file + "\"";
                    }
                }
            }
            return flag;
        };
        std::string pchFile;
        std::string pchFlag = pchFor(opt, pchFile);

        std::string cmd = nexaBuildCompileCmd(cxx, targetFlags + pchFlag, cppPath, exePath, opt, buildDll, buildShared, buildWin, modules.hasDll(), noConsole, linkUser32, linkHttp, linkSockets, linkGfx, linkGfx3d, noExceptions, noRtti, debugBuild, linkInputs);
        int ret = 1;
        bool slimEntryBuilt = false;
        std::string slimEntryFlags;  // the link flags the slim entry was built with, for a rebuild
#ifdef _WIN32
        // Below the C runtime's floor (see nexaWinEntryCpp): tried first, quietly, for an
        // executable that throws nothing, starts no thread and carries no C++ of its own.
        // Anything that goes wrong -- a library that wants the full startup, a toolchain that
        // will not link it -- costs one more build: the ordinary one, which shows its own
        // output as it always did.
        //
        // The one thread starter it takes is gfx.threads' pool (include/ParRows.hpp): its
        // workers keep no thread_local and nothing of the C runtime's beyond what the UCRT
        // sets up for each thread inside its own DLL, and what the entry leaves out -- TLS
        // callbacks -- is only ever for those.
        const size_t firstThread = cpp.find("CreateThread");
        const bool onlyPoolThreads = firstThread == std::string::npos ||
            (cpp.compare(firstThread, 41, "CreateThread(nullptr, 0, __nexa_par_main,") == 0 &&
             cpp.find("CreateThread", firstThread + 1) == std::string::npos);
        if (slimTarget && noExceptions && cppTarget == nexa::CppTarget::Windows && !buildDll && !buildShared &&
            nexaLinkInputsAreResourcesOnly(linkInputs) && !modules.inlineCppNeedsCxxRuntime() && !modules.hasForeignHeader() &&
            std::getenv("NEXA_NO_SLIM_ENTRY") == nullptr &&
            cpp.find("std::thread") == std::string::npos && cpp.find("thread_local") == std::string::npos &&
            cpp.find("<thread>") == std::string::npos && cpp.find("<mutex>") == std::string::npos &&
            onlyPoolThreads && cpp.find("_beginthread") == std::string::npos &&
            cpp.find("__declspec(thread)") == std::string::npos) {
            const bool withArgs = cpp.find("int main(int argc, char** argv)") != std::string::npos;
            { std::ofstream eo(cppPath, std::ios::app); eo << nexaWinEntryCpp(withArgs, noConsole); }
            const std::string log = cppPath + ".log";
            slimEntryFlags = " -nostartfiles -Wl,-e,__nexa_entry -Wl,--disable-runtime-pseudo-reloc";
            // The constants go in with the code, read+execute, as the Linux build's
            // noseparate-code puts them: one section header and one 512-byte block fewer.
            // lld's (every clang MinGW toolchain's); GNU ld has no such flag.
            if (cxx.find("clang") != std::string::npos) slimEntryFlags += " -Wl,-Xlink=-merge:.rdata=.text";
            const std::string scmd = cmd + slimEntryFlags;
            if (std::system((scmd + " > \"" + log + "\" 2>&1").c_str()) == 0) {
                ret = 0;
                slimEntryBuilt = true;
            } else {
                std::ofstream ro(cppPath, std::ios::trunc);
                ro << cpp;
            }
            std::remove(log.c_str());
        }
#elif defined(__linux__) && (defined(__x86_64__) || defined(__aarch64__))
        // The same below glibc's startup files (see kNexaLinuxEntry). Threads need nothing
        // from them, so a program that starts one is no exception here.
        if (slimTarget && noExceptions && cppTarget == nexa::CppTarget::Linux && !buildWin && !buildDll &&
            !buildShared && linkInputs.empty() && !modules.inlineCppNeedsCxxRuntime() && !modules.hasForeignHeader() &&
            std::getenv("NEXA_NO_SLIM_ENTRY") == nullptr && nexaGlibcHasStartMainInit()) {
            { std::ofstream eo(cppPath, std::ios::app); eo << kNexaLinuxEntry; }
            const std::string log = cppPath + ".log";
            slimEntryFlags = " -nostartfiles -Wl,-z,noseparate-code";
            const std::string scmd = cmd + slimEntryFlags;
            if (std::system((scmd + " > \"" + log + "\" 2>&1").c_str()) == 0) {
                ret = 0;
                slimEntryBuilt = true;
            } else {
                std::ofstream ro(cppPath, std::ios::trunc);
                ro << cpp;
            }
            std::remove(log.c_str());
        }
#endif
        if (slimEntryBuilt) {
            // built above
        } else if (pchFlag.empty()) {
            ret = std::system(cmd.c_str());
        } else {
            // With a PCH the compiler's output is held back for a moment: a complaint about
            // the PCH itself (a compiler update, a header that moved) is NexaC's to deal
            // with -- quietly, by building the plain way and making a fresh one next time --
            // while anything else is the program's, and is shown once as it always was.
            const std::string log = cppPath + ".log";
            ret = std::system((cmd + " > \"" + log + "\" 2>&1").c_str());
            std::string text;
            {
                std::ifstream lf(log, std::ios::binary);
                text.assign(std::istreambuf_iterator<char>(lf), std::istreambuf_iterator<char>());
            }
            std::remove(log.c_str());
            if (ret != 0 && (text.find("precompiled") != std::string::npos || text.find(".pch") != std::string::npos)) {
                std::error_code ec;
                std::filesystem::remove(pchFile, ec);
                cmd = nexaBuildCompileCmd(cxx, targetFlags, cppPath, exePath, opt, buildDll, buildShared, buildWin, modules.hasDll(), noConsole, linkUser32, linkHttp, linkSockets, linkGfx, linkGfx3d, noExceptions, noRtti, debugBuild, linkInputs);
                ret = std::system(cmd.c_str());
            } else if (!text.empty()) {
                std::cerr << text;
                std::cerr.flush();
            }
        }

        if (ret != 0 && sanitizeThisBuild && sanitizer != NexaSanitizer::None) {
            // The probe links a 3-line program; the real link adds -static-libstdc++, gfx/http
            // system libraries and --link inputs, any of which can be incompatible with the
            // sanitizer runtime. A debuggable binary is worth more than the instrumentation.
            std::cout << "[Nexa] Sanitizer flags (" << nexaSanitizerLabel(sanitizer)
                      << ") failed to link this program; retrying with plain -g.\n";
            std::cout.flush();
            sanitizer = NexaSanitizer::None;
            opt = "-g -O0";
            std::string cmdNoSan = nexaBuildCompileCmd(cxx, targetFlags, cppPath, exePath, opt, buildDll, buildShared, buildWin, modules.hasDll(), noConsole, linkUser32, linkHttp, linkSockets, linkGfx, linkGfx3d, noExceptions, noRtti, debugBuild, linkInputs);
            ret = std::system(cmdNoSan.c_str());
        }

        if (ret != 0) {
#ifdef _WIN32
            // clang++ is preferred when LLVM and MinGW are both installed, but an
            // MSVC-targeted clang cannot compile the helpers that need libstdc++
            // (std::to_chars). Walk every remaining candidate until one links.
            const char* next[] = {"clang++", "clang", "g++", "gcc"};
            for (const char* n : next) {
                if (ret == 0) break;
                if (std::string(n) == cxx) continue;
                std::string probe = "where ";
                probe += n;
                probe += " >nul 2>&1";
                if (std::system(probe.c_str()) != 0) continue;
                if (nexaWindowsCxxIsMsvcClang(n)) continue;
                std::cout << "[Nexa] " << nexaCxxDisplayName(cxx) << " failed, retrying with " << n << "...\n";
                std::cout.flush();
                cxx = n;
                targetFlags = "";
                std::string cmd2 = nexaBuildCompileCmd(cxx, targetFlags, cppPath, exePath, opt, buildDll, buildShared, buildWin, modules.hasDll(), noConsole, linkUser32, linkHttp, linkSockets, linkGfx, linkGfx3d, noExceptions, noRtti, debugBuild, linkInputs);
                ret = std::system(cmd2.c_str());
            }
#else
            if (!targetFlags.empty()) {
                std::string fallback = findMingwCxx();
                if (!fallback.empty()) {
                    std::cout << "[Nexa] clang++ failed, retrying with mingw-g++...\n";
                    cxx = fallback;
                    targetFlags = "";
                    std::cout.flush();
                    std::string cmd2 = nexaBuildCompileCmd(cxx, targetFlags, cppPath, exePath, opt, buildDll, buildShared, buildWin, modules.hasDll(), noConsole, linkUser32, linkHttp, linkSockets, linkGfx, linkGfx3d, noExceptions, noRtti, debugBuild, linkInputs);
                    ret = std::system(cmd2.c_str());
                }
            }
#endif
        }

        // --small asks for the smallest program, and -Os is not always it: it keeps libc++'s
        // string internals out of line, where -O2 inlines and folds them, so about one
        // program in four came out larger (9.7KB against 7.2KB at worst). So the program is
        // built at -O2 as well, quietly, and the smaller of the two is kept.
        if (ret == 0 && optimizeSize && !debugBuild && !buildDll && !buildShared && opt == "-Os") {
            std::filesystem::path ap(exePath);
            ap.replace_filename(ap.stem().string() + ".nexa-o2" + ap.extension().string());
            const std::string alt = ap.string();
            std::string pch2File;
            const std::string pch2 = pchFile.empty() ? std::string() : pchFor("-O2", pch2File);
            std::string c2 = nexaBuildCompileCmd(cxx, targetFlags + pch2, cppPath, alt, "-O2", buildDll, buildShared, buildWin, modules.hasDll(), noConsole, linkUser32, linkHttp, linkSockets, linkGfx, linkGfx3d, noExceptions, noRtti, debugBuild, linkInputs);
            c2 += slimEntryFlags;
#ifdef _WIN32
            c2 += " >nul 2>&1";
#else
            c2 += " >/dev/null 2>&1";
#endif
            std::error_code ec;
            if (std::system(c2.c_str()) == 0 && std::filesystem::exists(alt, ec) &&
                std::filesystem::file_size(alt, ec) < std::filesystem::file_size(exePath, ec)) {
                std::filesystem::remove(exePath, ec);
                std::filesystem::rename(alt, exePath, ec);
            }
            std::filesystem::remove(alt, ec);
        }

        // A stripped Linux program's section headers, their names and .comment are read by
        // neither the kernel nor the dynamic loader, which go by the program headers: ~1.2KB
        // of hello world's 5.3KB. Cut, as the --target builds are. Anything not an ELF this
        // understands (a .exe, a Mach-O) is left as it is; --debug keeps them for gdb.
        if (ret == 0 && !debugBuild && !buildDll && !buildShared && !buildWin && !buildWasm) {
            nexa::target::dropSectionHeaders(exePath);
        }

        // Debug builds keep the generated C++: the binary's DWARF refers to it by path, so
        // deleting it would leave the debugger with line numbers and no source to show.
        if (!debugBuild) std::remove(cppPath.c_str());

        if (ret != 0) {
            std::cerr << "[Nexa] Compilation failed.\n";
            if (debugBuild) std::cerr << "[Nexa] Generated C++ kept for inspection: " << cppPath << "\n";
            return 1;
        }

        nexaWriteBuildDeps(exePath, includedFiles, buildInputs);
        std::cout << "[Nexa] Build successful!\n";
        if (debugBuild) {
            std::cout << "[Nexa] Debug binary: " << exePath << "\n";
            std::cout << "[Nexa] Debug source: your .nxa (the debugger steps through it directly)\n";
            std::cout << "[Nexa] Generated C++: " << cppPath << " (kept; line info names it for runtime helpers)\n";
            if (!buildDll && !buildShared) {
                std::cout << "[Nexa] Debug it with: gdb \"" << exePath << "\"  (break <nexa fn name>, run)\n";
            }
            std::cout.flush();
        }

        if (runAfterBuild) {
            // A temp-file build is an absolute path, but a debug build runs the real output
            // ("myprog"), and no shell searches the current directory for a bare name.
            std::string runTarget = exePath;
            if (runTarget.find('/') == std::string::npos && runTarget.find('\\') == std::string::npos) {
#ifdef _WIN32
                runTarget = ".\\" + runTarget;
#else
                runTarget = "./" + runTarget;
#endif
            }
            int runRet = std::system(("\"" + runTarget + "\"").c_str());
            // --debug --run keeps the binary so it can be re-run under a debugger.
            if (!debugBuild) std::remove(exePath.c_str());
#ifdef _WIN32
            return runRet;
#else
            return WIFEXITED(runRet) ? WEXITSTATUS(runRet) : 127;
#endif
        }
        return 0;
    } catch (const std::exception& e) {
        if (!cppPath.empty() && !sourceOnly) {
            std::remove(cppPath.c_str());
            if (runAfterBuild && !debugBuild && !exePath.empty()) std::remove(exePath.c_str());
        }
        std::cerr << "[Nexa] Error: " << nexa::nexaTupleText(e.what()) << "\n";
        return 1;
    }
}
