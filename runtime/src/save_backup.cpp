// See save_backup.h. The copies lie in memcards-backup: auto/<when> made by itself, <when> by hand.
#include "save_backup.h"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <mutex>
#include <thread>
namespace fs = std::filesystem;
extern void rlog(const char* tag, const char* fmt, ...);
static const char* const CARDS = "memcards", * const KEEP = "memcards-backup", * const AUTO = "memcards-backup/auto"; static const size_t MOST = 10;
static std::atomic<int> s_open{0}; static std::atomic<int64_t> s_due{0}; static std::atomic<bool> s_busy{false}; static std::mutex s_mx;
static int64_t now_ms() { return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
static std::string stamp() { const time_t t = std::time(nullptr); char b[40]; const tm* l = std::localtime(&t); std::strftime(b, sizeof b, "%Y-%m-%d %H-%M-%S", l); return b; }
static bool is_card(const fs::path& p) { return p.extension() != ".part"; }
// what is in a folder of cards: a number made of all names and contents (0: no save in it). achievements.txt is copied too, but a new count there alone is no new save
static uint64_t mark(const fs::path& root, int* saves = nullptr, uint64_t* bytes = nullptr) {
    std::error_code ec; std::vector<std::pair<std::string, fs::path>> f; int n = 0; uint64_t all = 0;
    for (auto it = fs::recursive_directory_iterator(root, ec); !ec && it != fs::recursive_directory_iterator(); it.increment(ec)) {
        std::error_code e; if (it->is_directory(e)) { const std::string up = it->path().parent_path().filename().string(); if (up == "slot1" || up == "slot2") n++; } else if (it->is_regular_file(e) && is_card(it->path()) && it->path().filename() != "achievements.txt") f.push_back({fs::relative(it->path(), root, e).generic_string(), it->path()}); }
    std::sort(f.begin(), f.end()); uint64_t h = 1469598103934665603ull; std::vector<unsigned char> d(1 << 16); auto mix = [&](const unsigned char* p, size_t k) { for (size_t i = 0; i < k; i++) h = (h ^ p[i]) * 1099511628211ull; };
    for (auto& x : f) { mix((const unsigned char*)x.first.c_str(), x.first.size() + 1); if (FILE* q = std::fopen(x.second.string().c_str(), "rb")) { size_t k; while ((k = std::fread(d.data(), 1, d.size(), q)) > 0) { mix(d.data(), k); all += k; } std::fclose(q); } }
    if (saves) *saves = n; if (bytes) *bytes = all; return n ? (h ? h : 1) : 0;
}
static bool copy_cards(const fs::path& from, const fs::path& to, std::string& why) {
    std::error_code ec; const fs::path part = to.string() + ".part"; fs::remove_all(part, ec); fs::create_directories(part, ec);
    for (auto it = fs::recursive_directory_iterator(from, ec); !ec && it != fs::recursive_directory_iterator(); it.increment(ec)) { std::error_code e; const fs::path q = part / fs::relative(it->path(), from, e); if (it->is_directory(e)) fs::create_directories(q, e); else if (is_card(it->path())) { fs::create_directories(q.parent_path(), e); fs::copy_file(it->path(), q, e); std::error_code t; const auto at = fs::last_write_time(it->path(), t); if (!t) fs::last_write_time(q, at, t); } if (e) { why = e.message(); fs::remove_all(part, ec); return false; } }
    std::error_code n; for (auto it = fs::recursive_directory_iterator(from, n); !n && it != fs::recursive_directory_iterator(); it.increment(n)) { std::error_code e; if (!it->is_directory(e)) continue; const auto at = fs::last_write_time(it->path(), e); if (!e) fs::last_write_time(part / fs::relative(it->path(), from, e), at, e); }      // (the game shows when a save was made: it stays the time it was)
    if (!ec) fs::rename(part, to, ec); if (ec) { why = ec.message(); std::error_code e; fs::remove_all(part, e); return false; } return true;
}
static std::vector<fs::path> autos() { std::error_code ec; std::vector<fs::path> v; for (auto it = fs::directory_iterator(AUTO, ec); !ec && it != fs::directory_iterator(); it.increment(ec)) { std::error_code e; if (it->is_directory(e) && it->path().extension() != ".part") v.push_back(it->path()); } std::sort(v.begin(), v.end()); return v; }
bool backup_make(bool by_hand, std::string& where) {
    std::lock_guard<std::mutex> lk(s_mx); where.clear(); const uint64_t m = mark(CARDS); if (!m) return false; std::vector<fs::path> had = autos(); if (!by_hand && !had.empty() && mark(had.back()) == m) return false;
    std::error_code ec; const fs::path root = by_hand ? KEEP : AUTO; fs::create_directories(root, ec); const std::string s = stamp(); fs::path to = root / s; for (int i = 2; (fs::exists(to, ec) || (!by_hand && !had.empty() && to.filename() <= had.back().filename() && had.back().filename().string().compare(0, s.size(), s) == 0)) && i < 99; i++) to = root / (s + (i < 10 ? " 0" : " ") + std::to_string(i));
    std::string why; if (!copy_cards(CARDS, to, why)) { where = why; rlog("saves", "no backup: %s", why.c_str()); return false; }
    if (mark(to) != m && mark(CARDS) != m) { fs::remove_all(to, ec); s_due = now_ms() + 3000; return false; }      // (the game has written meanwhile: once more)
    if (!by_hand) { had.push_back(to); for (size_t i = 0; i + MOST < had.size(); i++) fs::remove_all(had[i], ec); } where = to.generic_string(); rlog("saves", "backup: %s", where.c_str()); return true;
}
void backup_written(bool open) { if (open) s_open++; else { if (s_open > 0) s_open--; s_due = now_ms() + 3000; } }
static void later() { if (s_busy.exchange(true)) return; std::thread([] { std::string w; backup_make(false, w); s_busy = false; }).detach(); }
void backup_wait() { for (int i = 0; i < 40 && s_busy; i++) std::this_thread::sleep_for(std::chrono::milliseconds(50)); }      // (the program ends: a copy that is being made may finish)
void backup_tick() { const int64_t d = s_due; if (!d || s_open > 0 || now_ms() < d) return; s_due = 0; later(); }
// cut off in the middle of backup_restore: the cards lie under another name; and halves of copies
void backup_begin() {
    std::error_code ec; const std::string old = std::string(CARDS) + ".restore-old", fresh = std::string(CARDS) + ".restore-new"; { std::lock_guard<std::mutex> lk(s_mx);
    if (mark(old) && !mark(CARDS)) { fs::remove_all(CARDS, ec); fs::rename(old, CARDS, ec); rlog("saves", "the cards are back in their place%s", ec ? ": no" : ""); } else fs::remove_all(old, ec);
    fs::remove_all(fresh, ec); fs::remove_all(std::string(CARDS) + ".restore-new.part", ec); std::vector<fs::path> half; for (const char* k : {KEEP, AUTO}) for (auto it = fs::directory_iterator(k, ec); !ec && it != fs::directory_iterator(); it.increment(ec)) if (it->path().extension() == ".part") half.push_back(it->path()); for (auto& h : half) fs::remove_all(h, ec); }
    later();
}
std::vector<SaveBackup> backup_list() {
    std::vector<SaveBackup> v; for (bool hand : {false, true}) { std::error_code ec; for (auto it = fs::directory_iterator(hand ? KEEP : AUTO, ec); !ec && it != fs::directory_iterator(); it.increment(ec)) {
        std::error_code e; const std::string n = it->path().filename().string(); if (!it->is_directory(e) || n == "auto" || it->path().extension() == ".part") continue; SaveBackup b; b.dir = it->path().generic_string(); b.when = n; b.by_hand = hand; mark(it->path(), &b.saves, &b.bytes); if (b.saves) v.push_back(b); } }
    std::sort(v.begin(), v.end(), [](const SaveBackup& a, const SaveBackup& b) { return a.when > b.when; }); return v;
}
bool backup_restore(const std::string& dir, std::string& why) {
    if (!mark(dir)) { why = "There is no save in this backup."; return false; } std::string w; if (mark(CARDS) && !backup_make(false, w) && !w.empty()) { why = "Your present saves could not be copied first: " + w; return false; }
    std::lock_guard<std::mutex> lk(s_mx); std::error_code ec; const fs::path fresh = std::string(CARDS) + ".restore-new", old = std::string(CARDS) + ".restore-old"; fs::remove_all(fresh, ec); fs::remove_all(old, ec); if (!copy_cards(dir, fresh, why)) return false;
    const bool had = fs::exists(CARDS, ec); if (had) { fs::rename(CARDS, old, ec); if (ec) { why = ec.message(); fs::remove_all(fresh, ec); return false; } }
    fs::rename(fresh, CARDS, ec); if (ec) { why = ec.message(); std::error_code e; if (had) fs::rename(old, CARDS, e); return false; } fs::remove_all(old, ec); rlog("saves", "back to %s", dir.c_str()); return true;
}
