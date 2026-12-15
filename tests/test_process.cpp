#include "check.hpp"
#include "process.hpp"
#include <windows.h>

using fsolve::run_capture;

TEST(run_capture_reads_stdout) {
    auto r = run_capture(L"cmd.exe /c echo hello", 1024, 5000);
    CHECK(r.started);
    CHECK(!r.timed_out);
    CHECK(r.out.find("hello") != std::string::npos);
    CHECK_EQ(r.exit_code, 0ul);
}

TEST(run_capture_times_out_and_kills_tree) {
    const ULONGLONG t0 = GetTickCount64();
    auto r = run_capture(L"cmd.exe /c ping -n 6 127.0.0.1 >nul", 1024, 300);
    CHECK(r.timed_out);
    CHECK(GetTickCount64() - t0 < 3000);
}

TEST(run_capture_caps_output) {
    auto r = run_capture(L"cmd.exe /c dir /s C:\\Windows\\System32", 1000, 20000);
    CHECK_EQ(r.out.size(), size_t(1000));
    CHECK(!r.timed_out);
}

TEST(run_capture_reports_missing_program) {
    auto r = run_capture(L"\"C:\\nope\\missing.exe\"", 10, 1000);
    CHECK(!r.started);
}
