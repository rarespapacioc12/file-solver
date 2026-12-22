#include "review.hpp"
#include "fold.hpp"
#include "tsv.hpp"
#include <cstdlib>
#include <map>

namespace fs = std::filesystem;

namespace fsolve {
namespace {
std::string hex64(uint64_t v) {
    char b[24];
    std::snprintf(b, sizeof b, "%016llx", static_cast<unsigned long long>(v));
    return b;
}
std::string num(double d) {
    char b[32];
    std::snprintf(b, sizeof b, "%.3f", d);
    return b;
}
}  // namespace

ReviewQueue::ReviewQueue(fs::path file) : file_(std::move(file)) {}

std::vector<ReviewItem> ReviewQueue::items() const {
    std::vector<ReviewItem> out;
    std::map<std::string, size_t> at;
    for (const auto& r : tsv_read(file_)) {
        if (r.size() >= 14 && r[0] == "add") {
            ReviewItem it;
            it.id = r[1];
            it.time = r[2];
            it.path = utf8_path(r[3]);
            it.size = static_cast<uint64_t>(parse_i64(r[4]));
            it.mtime = static_cast<uint64_t>(parse_i64(r[5]));
            it.label = r[6];
            it.rel = utf8_path(r[7]);
            it.confidence = std::strtod(r[8].c_str(), nullptr);
            it.tier = r[9];
            it.source = r[10];
            it.reason = r[11];
            it.alternatives = r[12];
            it.version = r[13];
            at[it.id] = out.size();
            out.push_back(std::move(it));
        } else if (r.size() >= 5 && r[0] == "resolved") {
            auto f = at.find(r[1]);
            if (f == at.end()) continue;
            out[f->second].status = r[3];
            out[f->second].detail = r[4];
        }
    }
    return out;
}

std::vector<ReviewItem> ReviewQueue::open_items() const {
    std::vector<ReviewItem> out;
    for (ReviewItem& it : items())
        if (it.status == "open") out.push_back(std::move(it));
    return out;
}

bool ReviewQueue::add(ReviewItem& item) {
    for (const ReviewItem& o : open_items())
        if (o.path == item.path && o.size == item.size && o.mtime == item.mtime) return false;
    item.id = new_record_id(path_utf8(item.path));
    item.time = now_stamp();
    return tsv_append(file_, {"add", item.id, item.time, path_utf8(item.path), std::to_string(item.size),
                              std::to_string(item.mtime), item.label, path_utf8(item.rel), num(item.confidence), item.tier,
                              item.source, item.reason, item.alternatives, item.version});
}

bool ReviewQueue::find(const std::string& id, ReviewItem& out) const {
    for (ReviewItem& it : items())
        if (it.id == id) { out = std::move(it); return true; }
    return false;
}

bool ReviewQueue::resolve(const std::string& id, const std::string& status, const std::string& detail) {
    return tsv_append(file_, {"resolved", id, now_stamp(), status, detail});
}

Corrections::Corrections(fs::path file) : file_(std::move(file)) {}

bool Corrections::add(Correction& c) {
    c.id = new_record_id(c.name);
    c.time = now_stamp();
    return tsv_append(file_, {"add", c.id, c.time, c.name, hex64(c.hash), c.predicted, c.label, path_utf8(c.rel),
                              c.reason, c.version, c.terms});
}

std::vector<Correction> Corrections::list() const {
    std::vector<Correction> out;
    for (const auto& r : tsv_read(file_)) {
        if (r.size() >= 11 && r[0] == "add") {
            Correction c;
            c.id = r[1];
            c.time = r[2];
            c.name = r[3];
            c.hash = std::strtoull(r[4].c_str(), nullptr, 16);
            c.predicted = r[5];
            c.label = r[6];
            c.rel = utf8_path(r[7]);
            c.reason = r[8];
            c.version = r[9];
            c.terms = r[10];
            out.push_back(std::move(c));
        } else if (r.size() >= 2 && r[0] == "forget") {
            std::erase_if(out, [&](const Correction& c) { return c.id == r[1]; });
        }
    }
    return out;
}

bool Corrections::find_hash(uint64_t hash, Correction& out) const {
    if (hash == 0) return false;
    bool found = false;
    for (Correction& c : list())
        if (c.hash == hash) { out = std::move(c); found = true; }
    return found;
}

bool Corrections::forget(const std::string& id) {
    for (const Correction& c : list())
        if (c.id == id) return tsv_append(file_, {"forget", id, now_stamp()});
    return false;
}

}  // namespace fsolve
