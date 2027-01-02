// The save files on the SD card (the original's AsyncSaver and SaveHelper backups). A card can take seconds over a write,
// so a thread does them: the game hands the whole file over and goes on. A file is replaced only once its new copy is whole,
// and the one before is kept as <path>.bak: cut the power at any moment and one of them still reads.
#pragma once
#include <string>
namespace disk {
void write(const std::string& path, std::string data);    // the whole file; only the latest waits if they come faster than the card
void append(const std::string& path, std::string data);   // at the file's end
void remove(const std::string& path);                     // with its backup
bool read(const std::string& path, std::string& out, bool text = true);   // what was last handed over, written yet or not; the backup if the file is missing or damaged
bool exists(const std::string& path);
void flush();                                             // waits until all of it is on the card
void stop();                                              // flush, and the thread ends (at exit)
}
