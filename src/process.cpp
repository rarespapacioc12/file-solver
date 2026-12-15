#include "process.hpp"
#include <windows.h>
#include <algorithm>

namespace fsolve {
namespace {

struct Handle {
    HANDLE h = nullptr;
    Handle() = default;
    Handle(const Handle&) = delete;
    Handle& operator=(const Handle&) = delete;
    ~Handle() { if (h && h != INVALID_HANDLE_VALUE) CloseHandle(h); }
};

}  // namespace

RunResult run_capture(const std::wstring& command_line, size_t max_out, unsigned timeout_ms) {
    RunResult r;
    SECURITY_ATTRIBUTES sa{sizeof sa, nullptr, TRUE};
    Handle rd, wr, nul, job, proc, thread;
    if (!CreatePipe(&rd.h, &wr.h, &sa, 64 * 1024)) return r;
    SetHandleInformation(rd.h, HANDLE_FLAG_INHERIT, 0);
    nul.h = CreateFileW(L"NUL", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa,
                        OPEN_EXISTING, 0, nullptr);

    job.h = CreateJobObjectW(nullptr, nullptr);
    if (job.h) {
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION li{};
        li.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE |
                                              JOB_OBJECT_LIMIT_PROCESS_MEMORY |
                                              JOB_OBJECT_LIMIT_PRIORITY_CLASS;
        li.BasicLimitInformation.PriorityClass = IDLE_PRIORITY_CLASS;
        li.ProcessMemoryLimit = static_cast<SIZE_T>(512) << 20;
        SetInformationJobObject(job.h, JobObjectExtendedLimitInformation, &li, sizeof li);
    }

    STARTUPINFOW si{};
    si.cb = sizeof si;
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = nul.h;
    si.hStdOutput = wr.h;
    si.hStdError = nul.h;
    PROCESS_INFORMATION pi{};
    std::wstring cmd = command_line;  // CreateProcessW may write to this buffer
    if (!CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, TRUE,
                        CREATE_NO_WINDOW | CREATE_SUSPENDED | IDLE_PRIORITY_CLASS, nullptr, nullptr,
                        &si, &pi))
        return r;
    proc.h = pi.hProcess;
    thread.h = pi.hThread;
    if (job.h) AssignProcessToJobObject(job.h, pi.hProcess);
    ResumeThread(pi.hThread);
    CloseHandle(wr.h);  // only the child holds the write end now: EOF when it exits
    wr.h = nullptr;
    r.started = true;

    const ULONGLONG deadline = GetTickCount64() + timeout_ms;
    char buf[16 * 1024];
    for (;;) {
        DWORD avail = 0;
        if (!PeekNamedPipe(rd.h, nullptr, 0, nullptr, &avail, nullptr)) break;  // child closed stdout
        if (avail > 0) {
            DWORD got = 0;
            const DWORD want = std::min<DWORD>(avail, static_cast<DWORD>(sizeof buf));
            if (!ReadFile(rd.h, buf, want, &got, nullptr) || got == 0) break;
            r.out.append(buf, got);
            if (r.out.size() >= max_out) {
                r.out.resize(max_out);
                TerminateProcess(pi.hProcess, 0);
                break;
            }
            continue;
        }
        if (GetTickCount64() >= deadline) {
            r.timed_out = true;
            TerminateProcess(pi.hProcess, 1);
            break;
        }
        WaitForSingleObject(pi.hProcess, 25);
    }
    WaitForSingleObject(pi.hProcess, 2000);
    GetExitCodeProcess(pi.hProcess, &r.exit_code);
    return r;  // job handle closes here and kills any leftover grandchildren
}

}  // namespace fsolve
