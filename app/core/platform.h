// The few things that differ between the PS4 and this computer.
#pragma once
#include <optional>

#include "json.h"

namespace orb::platform {

// Files. Every path is absolute on the PS4.
std::optional<Bytes> readFile(const std::string& path, size_t limit);  // Empty when missing; throws Refuse on failure.
std::optional<Bytes> readStart(const std::string& path, size_t bytes, size_t& size);  // The first bytes, and the size of the whole file. Empty when missing.
void writeFile(const std::string& path, const Bytes& data);            // Whole file, flushed to disk; throws Refuse.
bool renameFile(const std::string& from, const std::string& to);       // Replaces the target.
bool removeFile(const std::string& path);
bool removeFolder(const std::string& path);  // Only an empty one.
bool makeFolder(const std::string& path);    // True when it exists afterwards.
std::vector<std::string> listFolder(const std::string& path);
bool exists(const std::string& path);

// Network. Negative results are failures.
int connectTo(const std::string& host, int port);
int sendTo(int socket, const void* data, size_t size);
int receiveFrom(int socket, void* data, size_t size);
void disconnect(int socket);

// Threads.
class Mutex {
public:
    Mutex();
    ~Mutex();
    Mutex(const Mutex&) = delete;
    void lock();
    void unlock();

private:
    void* handle;
};
struct Locked {
    explicit Locked(Mutex& m) : mutex(m) { mutex.lock(); }
    ~Locked() { mutex.unlock(); }
    Locked(const Locked&) = delete;
    Mutex& mutex;
};
void* startThread(const char* name, void* (*run)(void*), void* argument);  // Throws Refuse.
void waitForThread(void* thread);
void sleepMs(int milliseconds);

// Sound: 16-bit stereo at 48 kHz, in blocks of SOUND_BLOCK frames.
inline constexpr size_t SOUND_BLOCK = 1024;
int openSound();                                    // Throws Refuse. Used by one thread, one at a time.
bool playSound(int sound, const int16_t* block);    // Returns when there is room for the next block.
void closeSound(int sound);                         // After the last block was heard.

// Gives a package to the PS4's own installer, which works on by itself. Throws Refuse with its reason when it does not take it.
void installPackage(const std::string& path, const std::string& contentId, const std::string& name);
void closeApp();  // Back to the home screen.

int64_t unixTime();
int64_t milliseconds();  // Since some moment. Setting the clock does not change it.
bool randomBytes(void* out, size_t size);
std::string resource(const char* name);    // Path of a file that ships with the app.
std::vector<std::string> fallbackFonts();  // For letters that the app's own font lacks.
void log(const std::string& line);

}  // namespace orb::platform
