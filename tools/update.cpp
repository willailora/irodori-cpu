// Modified in 2026 by willailora for the Windows (MSVC) and AVX2 build; see the Windows section of README.md.
#include "update.h"

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <vector>

#include "process.h"
#include "version.h"

#ifdef _WIN32
int irodori::update(int, char **) {
    throw std::runtime_error("update is not supported on Windows");
}
#else
namespace fs = std::filesystem;

namespace irodori {

namespace {

constexpr const char * kRepository = "nyosegawa/irodori-cpu";

std::string trimmed(std::string s) {
    while (!s.empty() && (s.back() == '\n' || s.back() == '\r' || s.back() == ' ')) s.pop_back();
    return s;
}

std::vector<int> numbers(const std::string & version) {
    std::vector<int> out;
    size_t at = 0;
    while (at < version.size()) {
        const size_t dot = version.find('.', at);
        out.push_back(std::stoi(version.substr(at, dot - at)));
        if (dot == std::string::npos) break;
        at = dot + 1;
    }
    return out;
}

// The latest release's version: where /releases/latest redirects, which needs no API and no token.
std::string latest() {
    if (!on_path("curl")) throw std::runtime_error("curl is needed to find the latest release");
    const std::string url = std::string("https://github.com/") + kRepository + "/releases/latest";
    const Finished f = run({"curl", "-fsLI", "-o", "/dev/null", "-w", "%{url_effective}", url}, true, true);
    const size_t tag = f.out.rfind("/v");
    if (f.code != 0 || tag == std::string::npos) throw std::runtime_error("cannot read the latest release from " + url);
    return trimmed(f.out.substr(tag + 2));
}

// The installer's folder of this binary, ~/.local/share/irodori-cpu/<version>/, or empty when it was put elsewhere.
fs::path installed_root() {
    const char * home = std::getenv("HOME");
    std::error_code e;
    const fs::path self = fs::canonical("/proc/self/exe", e);
    if (!home || e) return {};
    const fs::path root = fs::weakly_canonical(fs::path(home) / ".local" / "share" / "irodori-cpu", e);
    return self.parent_path().parent_path() == root ? root : fs::path();
}

}  // namespace

int update(int argc, char ** argv) {
    bool check = false;
    for (int i = 2; i < argc; i++) {
        if (std::string(argv[i]) == "--check") {
            check = true;
        } else {
            throw std::runtime_error(std::string("there is no option ") + argv[i] + "; the option is --check");
        }
    }
    const std::string newest = latest();
    const std::string current = IRODORI_CPU_VERSION;
    if (numbers(newest) <= numbers(current)) {
        std::fprintf(stderr, "irodori-cpu %s is the latest release\n", current.c_str());
        return 0;
    }
    if (check) {
        std::fprintf(stderr, "irodori-cpu %s is out (this is %s); irodori-cpu update installs it\n", newest.c_str(), current.c_str());
        return 0;
    }
    if (installed_root().empty()) {
        throw std::runtime_error("irodori-cpu " + newest + " is out, and this irodori-cpu was not put in place by install.sh, so it is left as "
                                 "it is: run install.sh, or pull and build again");
    }
    std::fprintf(stderr, "irodori-cpu %s is out (this is %s); running the installer\n", newest.c_str(), current.c_str());
    const std::string script = (fs::temp_directory_path() / ("irodori-cpu-install-" + newest + ".sh")).string();
    const std::string tag = "v" + newest;
    const Finished fetched =
        run({"curl", "-fsSL", "-o", script, std::string("https://raw.githubusercontent.com/") + kRepository + "/" + tag + "/install.sh"}, false);
    if (fetched.code != 0) throw std::runtime_error("cannot download install.sh of " + tag);
    const Finished installed = run({"sh", script, "--version", newest, "--no-modify-path"}, false);
    std::error_code e;
    fs::remove(script, e);
    return installed.code;
}

}  // namespace irodori
#endif
