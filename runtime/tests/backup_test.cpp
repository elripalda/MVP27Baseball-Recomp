#include "save_backup.h"
#include <cstdarg>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <thread>
#include <chrono>
namespace fs = std::filesystem; void rlog(const char*, const char*, ...) {}
static void put(const char* p, const std::string& s) { fs::create_directories(fs::path(p).parent_path()); std::ofstream(p, std::ios::binary) << s; } static std::string get(const char* p) { std::ifstream f(p, std::ios::binary); return {std::istreambuf_iterator<char>(f), {}}; }
static int bad = 0; static void is(bool x, const char* t) { std::printf("%s %s\n", x ? "ok   " : "WRONG", t); bad += !x; }
int main() {
    const fs::path T = fs::temp_directory_path() / "mvp27_backup_test"; fs::remove_all(T); fs::create_directories(T); fs::current_path(T); std::string w;
    is(!backup_make(false, w) && w.empty(), "no save, no copy"); const char* A = "memcards/mvp27/slot1/BASLUS-21582DYN/BASLUS-21582DYN"; put(A, "one"); is(backup_make(false, w), "the first save"); is(!backup_make(false, w) && w.empty(), "nothing new, no second copy");
    for (int i = 0; i < 14; i++) { put(A, "state " + std::to_string(i)); backup_make(false, w); } auto L = backup_list(); is(L.size() == 10, "ten are kept"); is(L[0].saves == 1 && get((L[0].dir + "/mvp27/slot1/BASLUS-21582DYN/BASLUS-21582DYN").c_str()) == "state 13", "the newest is on top"); is(get((L[9].dir + "/mvp27/slot1/BASLUS-21582DYN/BASLUS-21582DYN").c_str()) == "state 4", "the oldest is the tenth");
    put(A, "now"); is(backup_restore(L[3].dir, w) && get(A) == "state 10", "back to an older one"); L = backup_list(); is(get((L[0].dir + "/mvp27/slot1/BASLUS-21582DYN/BASLUS-21582DYN").c_str()) == "now", "what was there before is kept"); is(!backup_restore("memcards-backup/auto/none", w) && get(A) == "state 10", "a backup that isn't there changes nothing"); is(!fs::exists("memcards.restore-old") && !fs::exists("memcards.restore-new"), "nothing left over");
    is(backup_make(true, w) && w.find("auto") == std::string::npos, "one by hand"); for (int i = 0; i < 12; i++) { put(A, "later " + std::to_string(i)); backup_make(false, w); } int hand = 0; for (auto& b : backup_list()) hand += b.by_hand; is(hand == 1, "the one by hand is never deleted");
    put(A, "half"); backup_written(true); backup_written(false); backup_written(true); for (int i = 0; i < 35; i++) { backup_tick(); std::this_thread::sleep_for(std::chrono::milliseconds(100)); } is(get((backup_list()[0].dir + "/mvp27/slot1/BASLUS-21582DYN/BASLUS-21582DYN").c_str()) != "half", "not while a file is open"); put(A, "whole"); backup_written(false); for (int i = 0; i < 36; i++) { backup_tick(); std::this_thread::sleep_for(std::chrono::milliseconds(100)); } is(get((backup_list()[0].dir + "/mvp27/slot1/BASLUS-21582DYN/BASLUS-21582DYN").c_str()) == "whole", "three seconds after the last one is closed");
    { auto n = backup_list().size(); put("memcards/achievements.txt", "streak 3"); is(!backup_make(false, w) && backup_list().size() == n, "a new count alone is no new save"); }
    put(A, "before the power cut"); backup_make(false, w); fs::rename("memcards", "memcards.restore-old"); fs::create_directories("memcards/mvp27/slot1"); fs::create_directories("memcards.restore-new/slot1/x"); fs::create_directories("memcards-backup/auto/2026-01-01 00-00-00.part/slot1");
    backup_begin(); is(get(A) == "before the power cut", "cut off while going back: the cards are there again"); is(!fs::exists("memcards.restore-old") && !fs::exists("memcards.restore-new") && !fs::exists("memcards-backup/auto/2026-01-01 00-00-00.part"), "no halves left"); std::this_thread::sleep_for(std::chrono::milliseconds(500));
    put(A, "good"); put("memcards.restore-old/mvp27/slot1/x/x", "older"); backup_begin(); is(get(A) == "good" && !fs::exists("memcards.restore-old"), "cards in place are never replaced by old ones"); std::this_thread::sleep_for(std::chrono::milliseconds(500));
    { put(A, "yesterday"); const fs::path D = fs::path(A).parent_path(); const auto y = fs::file_time_type::clock::now() - std::chrono::hours(30); fs::last_write_time(A, y); fs::last_write_time(D, y); backup_make(false, w); const std::string keep = w; put(A, "today"); is(backup_restore(keep, w) && get(A) == "yesterday", "back to yesterday");
      const auto off = [&](const fs::path& p) { return std::abs(std::chrono::duration_cast<std::chrono::seconds>(fs::last_write_time(p) - y).count()); }; is(off(A) < 3 && off(D) < 3, "a save keeps the time it was made"); }
    std::printf("%d wrong\n", bad); return bad;
}
