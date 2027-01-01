// Copies of the memory cards (save_backup.cpp): the last ten states, each made a moment after the game has written a save and all its files are closed.
#pragma once
#include <cstdint>
#include <string>
#include <vector>
struct SaveBackup { std::string dir, when; bool by_hand = false; int saves = 0; uint64_t bytes = 0; };       // when: 2026-12-31 05-44-10
void backup_written(bool open);                        // iop_mc.cpp: a file of the card has been opened for writing, or closed after it
void backup_tick();                                    // every vsync
void backup_begin();                                   // at the start: what the last run may have left without a copy
std::vector<SaveBackup> backup_list();                 // the newest first
bool backup_make(bool by_hand, std::string& where);    // now; false: where says why, or is empty when there is nothing new
bool backup_restore(const std::string& dir, std::string& why);       // not while the game runs. How it was before is copied first
