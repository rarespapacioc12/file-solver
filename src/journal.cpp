#include "journal.hpp"
#include "fold.hpp"
#include "mover.hpp"
#include "seen_cache.hpp"
#include "tsv.hpp"
#include <windows.h>
#include <algorithm>
#include <cwctype>
#include <map>

namespace fs = std::filesystem;

namespace fsolve {
namespace {

std::string hex64(uint64_t v) {
    char b[24];
    std::snprintf(b, sizeof b, "%016llx", static_cast<unsigned long long>(v));
    return b;
}
uint64_t unhex64(const std::string& s) { return std::strtoull(s.c_str(), nullptr, 16); }

bool exists_file(const fs::path& p) {
    const DWORD a = GetFileAttributesW(p.c_str());
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}

}  // namespace

uint64_t quick_hash(const fs::path& file, uint64_t* size_out) {
    HANDLE h = CreateFileW(file.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                           OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
    if (h == INVALID_HANDLE_VALUE) return 0;
    LARGE_INTEGER sz{};
    GetFileSizeEx(h, &sz);
    const uint64_t size = static_cast<uint64_t>(sz.QuadPart);
    if (size_out) *size_out = size;
    uint64_t hash = fnv1a(&size, sizeof size);
    constexpr uint64_t kChunk = 4ull << 20;
    std::vector<char> buf(1 << 20);
    auto hash_range = [&](uint64_t from, uint64_t len) {
        LARGE_INTEGER pos;
        pos.QuadPart = static_cast<LONGLONG>(from);
        if (!SetFilePointerEx(h, pos, nullptr, FILE_BEGIN)) return false;
        while (len > 0) {
            DWORD got = 0;
            const DWORD want = static_cast<DWORD>(std::min<uint64_t>(len, buf.size()));
            if (!ReadFile(h, buf.data(), want, &got, nullptr)) return false;
            if (got == 0) break;
            hash = fnv1a(buf.data(), got, hash);
            len -= got;
        }
        return true;
    };
    bool ok = hash_range(0, std::min(size, kChunk));
    if (ok && size > kChunk) ok = hash_range(std::max(kChunk, size - kChunk), size - std::max(kChunk, size - kChunk));
    CloseHandle(h);
    return ok ? (hash ? hash : 1) : 0;
}

const char* state_name(MoveRecord::State s) {
    switch (s) {
        case MoveRecord::State::Pending: return "pending";
        case MoveRecord::State::Done: return "done";
        case MoveRecord::State::Failed: return "failed";
        case MoveRecord::State::Undone: return "undone";
    }
    return "?";
}

Journal::Journal(fs::path file) : file_(std::move(file)) {}

fs::path Journal::move(const fs::path& src, const fs::path& dir, std::string_view kind, std::string_view label,
                       std::error_code& ec, std::string* id_out) {
    uint64_t size = 0;
    const uint64_t hash = quick_hash(src, &size);
    const std::string id = new_record_id(path_utf8(src));
    if (id_out) *id_out = id;
    if (!tsv_append(file_, {"intent", id, now_stamp(), path_utf8(src), path_utf8(dir), std::string(kind),
                            std::string(label), std::to_string(size), hex64(hash)})) {
        // No journal, no move: an unrecorded move could not be undone.
        ec = std::make_error_code(std::errc::io_error);
        return {};
    }
    const fs::path dst = move_into(src, dir, ec);
    if (ec) {
        tsv_append(file_, {"failed", id, now_stamp(), ec.message()});
        return {};
    }
    // Verify: the destination holds the file, the source is gone.
    std::error_code e2;
    const uint64_t got = fs::file_size(dst, e2);
    if (e2 || got != size || exists_file(src)) {
        // The rename happened, so the record is "done" (and undoable); the warning is kept with it.
        tsv_append(file_, {"done", id, now_stamp(), path_utf8(dst)});
        tsv_append(file_, {"warn", id, now_stamp(), "verification failed after move"});
        ec = std::make_error_code(std::errc::io_error);
        return dst;
    }
    tsv_append(file_, {"done", id, now_stamp(), path_utf8(dst)});
    return dst;
}

std::vector<MoveRecord> Journal::records() const {
    std::vector<MoveRecord> out;
    std::map<std::string, size_t> at;
    for (const auto& r : tsv_read(file_)) {
        if (r.size() < 3) continue;
        if (r[0] == "intent" && r.size() >= 9) {
            MoveRecord m;
            m.id = r[1];
            m.time = r[2];
            m.src = utf8_path(r[3]);
            m.dest_dir = utf8_path(r[4]);
            m.kind = r[5];
            m.label = r[6];
            m.size = static_cast<uint64_t>(parse_i64(r[7]));
            m.hash = unhex64(r[8]);
            at[m.id] = out.size();
            out.push_back(std::move(m));
            continue;
        }
        auto it = at.find(r[1]);
        if (it == at.end() || r.size() < 4) continue;
        MoveRecord& m = out[it->second];
        if (r[0] == "done") { m.final_path = utf8_path(r[3]); m.state = MoveRecord::State::Done; }
        else if (r[0] == "failed") { m.error = r[3]; m.state = MoveRecord::State::Failed; }
        else if (r[0] == "warn") { m.error = r[3]; }
        else if (r[0] == "undone") { m.undone_by = r[3]; m.state = MoveRecord::State::Undone; }
    }
    return out;
}

int Journal::recover() {
    int settled = 0;
    for (const MoveRecord& m : records()) {
        if (m.state != MoveRecord::State::Pending) continue;
        ++settled;
        if (exists_file(m.src)) {
            tsv_append(file_, {"failed", m.id, now_stamp(), "interrupted before the move (file still at source)"});
            continue;
        }
        // Look for the file among the names move_into would have picked.
        fs::path found;
        for (int a = 0; a < 1000 && found.empty(); ++a) {
            const fs::path cand = m.dest_dir / candidate_name(m.src.filename(), a);
            if (!exists_file(cand)) {
                if (a > 0) break;
                continue;
            }
            uint64_t size = 0;
            if (quick_hash(cand, &size) == m.hash && size == m.size) found = cand;
        }
        if (!found.empty()) tsv_append(file_, {"done", m.id, now_stamp(), path_utf8(found)});
        else tsv_append(file_, {"failed", m.id, now_stamp(), "interrupted: file neither at source nor in destination"});
    }
    return settled;
}

bool Journal::undo(std::string_view spec, std::string& msg) {
    const std::vector<MoveRecord> recs = records();
    const MoveRecord* m = nullptr;
    if (spec == "last") {
        for (auto it = recs.rbegin(); it != recs.rend(); ++it)
            if (it->state == MoveRecord::State::Done && it->kind != "undo") { m = &*it; break; }
        if (!m) { msg = "nothing to undo"; return false; }
    } else {
        for (const MoveRecord& r : recs)
            if (r.id == spec) m = &r;
        if (!m) { msg = "no move with id " + std::string(spec); return false; }
    }
    if (m->state == MoveRecord::State::Undone) { msg = "move " + m->id + " was already undone by " + m->undone_by; return false; }
    if (m->state != MoveRecord::State::Done) { msg = "move " + m->id + " is " + state_name(m->state) + ", nothing to undo"; return false; }
    if (m->kind == "undo") { msg = "move " + m->id + " is itself an undo"; return false; }
    uint64_t size = 0;
    const uint64_t hash = quick_hash(m->final_path, &size);
    if (hash == 0) { msg = "cannot undo " + m->id + ": " + path_utf8(m->final_path) + " is gone or unreadable"; return false; }
    if (size != m->size || hash != m->hash) {
        msg = "cannot undo " + m->id + ": " + path_utf8(m->final_path) + " changed since it was moved";
        return false;
    }
    const std::string uid = new_record_id(m->id);
    tsv_append(file_, {"intent", uid, now_stamp(), path_utf8(m->final_path), path_utf8(m->src.parent_path()), "undo",
                       m->id, std::to_string(size), hex64(hash)});
    std::error_code ec;
    const fs::path back = move_into_named(m->final_path, m->src.parent_path(), m->src.filename(), ec);
    if (ec) {
        tsv_append(file_, {"failed", uid, now_stamp(), ec.message()});
        msg = "cannot undo " + m->id + ": " + ec.message();
        return false;
    }
    tsv_append(file_, {"done", uid, now_stamp(), path_utf8(back)});
    tsv_append(file_, {"undone", m->id, now_stamp(), uid});
    msg = "undone " + m->id + ": " + path_utf8(m->final_path) + " -> " + path_utf8(back);
    return true;
}

}  // namespace fsolve
