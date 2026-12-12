// Modified in 2026 by willailora for the Windows (MSVC) and AVX2 build; see the Windows section of README.md.
#include "process.h"

#ifdef _WIN32
#include <cstdlib>
#include <filesystem>
#include <windows.h>

namespace irodori {
namespace {

struct Handle {
    HANDLE value = nullptr;
    Handle() = default;
    Handle(const Handle &) = delete;
    Handle & operator=(const Handle &) = delete;
    ~Handle() { close(); }
    void close() {
        if (value && value != INVALID_HANDLE_VALUE) CloseHandle(value);
        value = nullptr;
    }
};

std::wstring executable(const std::string & program) {
    std::wstring name = std::filesystem::u8path(program).wstring();
    if (name.find(L'.') == std::wstring::npos) name += L".exe";
    const wchar_t * search = _wgetenv(L"PATH");
    if (!search || !*search) return {};
    wchar_t path[32768];
    const DWORD n = SearchPathW(search, name.c_str(), nullptr, (DWORD) std::size(path), path, nullptr);
    return n && n < std::size(path) ? path : L"";
}

// The CRT interprets backslashes specially before quotes, including the closing quote.
std::wstring quote(const std::wstring & arg) {
    std::wstring out = L"\"";
    size_t slashes = 0;
    for (wchar_t c : arg) {
        if (c == L'\\') {
            ++slashes;
            continue;
        }
        out.append(c == L'"' ? 2 * slashes + 1 : slashes, L'\\');
        slashes = 0;
        out += c;
    }
    out.append(2 * slashes, L'\\');
    return out + L'"';
}

}  // namespace

bool on_path(const std::string & program) { return !executable(program).empty(); }

Finished run(const std::vector<std::string> & args, bool capture, bool quiet) {
    Finished f;
    if (args.empty()) return f;
    const std::wstring path = executable(args.front());
    if (path.empty()) return f;
    std::wstring cmd;
    for (const auto & arg : args) {
        if (!cmd.empty()) cmd += L' ';
        cmd += quote(std::filesystem::u8path(arg).wstring());
    }
    SECURITY_ATTRIBUTES sa{sizeof(sa), nullptr, TRUE};
    Handle nul, read, write, err;
    nul.value = CreateFileW(L"NUL", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                            &sa, OPEN_EXISTING, 0, nullptr);
    if (nul.value == INVALID_HANDLE_VALUE) return f;
    if (capture && (!CreatePipe(&read.value, &write.value, &sa, 0) || !SetHandleInformation(read.value, HANDLE_FLAG_INHERIT, 0))) return f;
    HANDLE self = GetCurrentProcess();
    DuplicateHandle(self, GetStdHandle(STD_ERROR_HANDLE), self, &err.value, 0, TRUE, DUPLICATE_SAME_ACCESS);
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = nul.value;
    si.hStdError = quiet || !err.value ? nul.value : err.value;
    si.hStdOutput = capture ? write.value : err.value ? err.value : nul.value;
    PROCESS_INFORMATION child{};
    if (!CreateProcessW(path.c_str(), cmd.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &child)) return f;
    CloseHandle(child.hThread);
    write.close();
    if (capture) {
        char buf[4096];
        DWORD n;
        while (ReadFile(read.value, buf, sizeof buf, &n, nullptr) && n) f.out.append(buf, n);
    }
    DWORD code;
    if (WaitForSingleObject(child.hProcess, INFINITE) == WAIT_OBJECT_0 && GetExitCodeProcess(child.hProcess, &code)) f.code = (int) code;
    CloseHandle(child.hProcess);
    return f;
}

}  // namespace irodori

#else
#include <algorithm>
#include <cerrno>
#include <cstdlib>
#include <fcntl.h>
#include <spawn.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

extern char ** environ;

namespace irodori {

Finished run(const std::vector<std::string> & args, bool capture, bool quiet) {
    Finished f;
    int pipe_fds[2] = {-1, -1};
    if (capture && pipe(pipe_fds) != 0) return f;
    posix_spawn_file_actions_t actions;
    posix_spawn_file_actions_init(&actions);
    posix_spawn_file_actions_addopen(&actions, 0, "/dev/null", O_RDONLY, 0);
    if (capture) {
        posix_spawn_file_actions_adddup2(&actions, pipe_fds[1], 1);
        posix_spawn_file_actions_addclose(&actions, pipe_fds[0]);
        posix_spawn_file_actions_addclose(&actions, pipe_fds[1]);
    } else {
        posix_spawn_file_actions_adddup2(&actions, 2, 1);
    }
    if (quiet) posix_spawn_file_actions_addopen(&actions, 2, "/dev/null", O_WRONLY, 0);
    std::vector<char *> argv;
    for (const std::string & a : args) argv.push_back(const_cast<char *>(a.c_str()));
    argv.push_back(nullptr);
    pid_t pid = 0;
    const int spawned = posix_spawnp(&pid, argv[0], &actions, nullptr, argv.data(), environ);
    posix_spawn_file_actions_destroy(&actions);
    if (capture) close(pipe_fds[1]);
    if (spawned != 0) {
        if (capture) close(pipe_fds[0]);
        return f;
    }
    if (capture) {
        char buffer[4096];
        for (ssize_t n; (n = read(pipe_fds[0], buffer, sizeof buffer)) != 0;) {
            if (n < 0 && errno == EINTR) continue;
            if (n < 0) break;
            f.out.append(buffer, (size_t) n);
        }
        close(pipe_fds[0]);
    }
    int status = 0;
    while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {}
    f.code = WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status);
    return f;
}

bool on_path(const std::string & program) {
    const char * path = std::getenv("PATH");
    if (!path) return false;
    const std::string all = path;
    for (size_t at = 0; at <= all.size();) {
        const size_t end = std::min(all.find(':', at), all.size());
        const std::string candidate = (end > at ? all.substr(at, end - at) : std::string(".")) + "/" + program;
        if (access(candidate.c_str(), X_OK) == 0) return true;
        at = end + 1;
    }
    return false;
}

}  // namespace irodori
#endif
