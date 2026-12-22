#pragma once
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

namespace fsolve {

// Identity of a file's content without reading all of a huge file: FNV-1a of the
// size, the first 4 MB and the last 4 MB. Returns 0 if unreadable.
uint64_t quick_hash(const std::filesystem::path& file, uint64_t* size_out = nullptr);

// Append-only, write-ahead journal of every move (moves.tsv):
//   intent  ID TIME SRC DEST_DIR KIND LABEL SIZE HASH   written BEFORE the move
//   done    ID TIME FINAL_PATH                           after the move was verified
//   failed  ID TIME REASON                               the move did not happen
//   warn    ID TIME TEXT                                 moved, but post-move verification complained
//   undone  ID TIME UNDO_ID                              a later undo put it back
// Undo uses only these records (never guesses), and refuses unless the file at
// FINAL_PATH still has the recorded size and hash.
struct MoveRecord {
    enum class State { Pending, Done, Failed, Undone };
    std::string id, time, kind, label, error, undone_by;
    std::filesystem::path src, dest_dir, final_path;
    uint64_t size = 0, hash = 0;
    State state = State::Pending;
};
const char* state_name(MoveRecord::State s);

class Journal {
public:
    explicit Journal(std::filesystem::path file);
    // move_into() with write-ahead logging and verification (destination exists
    // with the recorded size, source gone). kind: subject | desktop | semantic |
    // review | correction | undo. On failure returns {} with ec set; if the file
    // moved but verification failed, returns the new path AND sets ec.
    std::filesystem::path move(const std::filesystem::path& src, const std::filesystem::path& dir, std::string_view kind,
                               std::string_view label, std::error_code& ec, std::string* id_out = nullptr);
    std::vector<MoveRecord> records() const;  // oldest first
    // Settles intents left by an interrupted run by looking at the disk: the
    // file still at SRC = not moved; found in DEST_DIR with the same size and
    // hash = moved. Returns how many were settled.
    int recover();
    // spec: a record id or "last" (the newest done move that is not an undo).
    bool undo(std::string_view spec, std::string& message);
    const std::filesystem::path& file() const { return file_; }

private:
    std::filesystem::path file_;
};

}  // namespace fsolve
