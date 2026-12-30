// Host side of platform.h. /data and /user live under $ORBEATS_ROOT, never on the real disk root.
#include <dirent.h>
#include <fcntl.h>
#include <netdb.h>
#include <pthread.h>
#include <sys/random.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <unistd.h>

#include <ctime>

#include "platform.h"

namespace orb::platform {

static std::string at(const std::string& path) {
    if (path.compare(0, 6, "/data/") && path.compare(0, 6, "/user/")) return path;
    const char* root = getenv("ORBEATS_ROOT");
    if (!root || !*root) throw Refuse("set ORBEATS_ROOT first");
    return root + path;
}

std::optional<Bytes> readFile(const std::string& path, size_t limit) {
    int file = open(at(path).c_str(), O_RDONLY);
    if (file < 0) {
        if (errno == ENOENT || errno == ENOTDIR) return std::nullopt;
        throw Refuse("cannot read " + path);
    }
    Bytes out;
    char buffer[65536];
    ssize_t n;
    while ((n = read(file, buffer, sizeof buffer)) > 0 && out.size() <= limit) out.append(buffer, size_t(n));
    close(file);
    if (n < 0 || out.size() > limit) throw Refuse("cannot read " + path);
    return out;
}
std::optional<Bytes> readStart(const std::string& path, size_t bytes, size_t& size) {
    int file = open(at(path).c_str(), O_RDONLY);
    struct stat info;
    if (file < 0 || fstat(file, &info) || !S_ISREG(info.st_mode)) {
        if (file >= 0) close(file);
        return std::nullopt;
    }
    size = size_t(info.st_size);
    Bytes out(std::min(bytes, size), '\0');
    ssize_t n = read(file, out.data(), out.size());
    close(file);
    out.resize(size_t(std::max<ssize_t>(n, 0)));
    return out;
}
void writeFile(const std::string& path, const Bytes& data) {
    int file = open(at(path).c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0666);
    bool ok = file >= 0;
    for (size_t done = 0; ok && done < data.size();) {
        ssize_t n = write(file, data.data() + done, data.size() - done);
        ok = n > 0, done += ok ? size_t(n) : 0;
    }
    if (file >= 0) ok = !fsync(file) && ok, close(file);
    if (!ok) throw Refuse("cannot write " + path);
}
bool renameFile(const std::string& from, const std::string& to) { return !rename(at(from).c_str(), at(to).c_str()); }
bool removeFile(const std::string& path) { return !unlink(at(path).c_str()); }
bool removeFolder(const std::string& path) { return !rmdir(at(path).c_str()); }
bool makeFolder(const std::string& path) { return !mkdir(at(path).c_str(), 0777) || errno == EEXIST; }
bool exists(const std::string& path) { return !access(at(path).c_str(), F_OK); }
std::vector<std::string> listFolder(const std::string& path) {
    std::vector<std::string> out;
    if (DIR* dir = opendir(at(path).c_str())) {
        while (dirent* e = readdir(dir)) out.push_back(e->d_name);
        closedir(dir);
    }
    return out;
}

int connectTo(const std::string& host, int port) {
    addrinfo hints{}, *found = nullptr;
    hints.ai_socktype = SOCK_STREAM;
    if (getaddrinfo(host.c_str(), std::to_string(port).c_str(), &hints, &found)) return -1;
    int out = -1;
    for (addrinfo* a = found; a && out < 0; a = a->ai_next) {
        out = socket(a->ai_family, a->ai_socktype, a->ai_protocol);
        timeval wait{20, 0};
        setsockopt(out, SOL_SOCKET, SO_RCVTIMEO, &wait, sizeof wait);
        setsockopt(out, SOL_SOCKET, SO_SNDTIMEO, &wait, sizeof wait);
        if (connect(out, a->ai_addr, a->ai_addrlen)) close(out), out = -1;
    }
    freeaddrinfo(found);
    return out;
}
int sendTo(int s, const void* data, size_t size) { return int(send(s, data, size, MSG_NOSIGNAL)); }
int receiveFrom(int s, void* data, size_t size) { return int(recv(s, data, size, 0)); }
void disconnect(int s) { close(s); }

Mutex::Mutex() : handle(new pthread_mutex_t) { pthread_mutex_init(static_cast<pthread_mutex_t*>(handle), nullptr); }
Mutex::~Mutex() {
    pthread_mutex_destroy(static_cast<pthread_mutex_t*>(handle));
    delete static_cast<pthread_mutex_t*>(handle);
}
void Mutex::lock() { pthread_mutex_lock(static_cast<pthread_mutex_t*>(handle)); }
void Mutex::unlock() { pthread_mutex_unlock(static_cast<pthread_mutex_t*>(handle)); }
void* startThread(const char*, void* (*run)(void*), void* argument) {
    pthread_t thread;
    pthread_attr_t attributes;
    if (pthread_attr_init(&attributes)) throw Refuse("cannot set up a thread");
    const bool failed = pthread_attr_setstacksize(&attributes, 2 << 20) || pthread_create(&thread, &attributes, run, argument);
    pthread_attr_destroy(&attributes);
    if (failed) throw Refuse("cannot start a thread");
    return reinterpret_cast<void*>(thread);
}
void waitForThread(void* thread) { pthread_join(reinterpret_cast<pthread_t>(thread), nullptr); }
void sleepMs(int milliseconds) { usleep(useconds_t(milliseconds) * 1000); }

// No sound here. What would be heard goes to $ORBEATS_SOUND, if that is set.
static FILE* heard = nullptr;
int openSound() {
    if (const char* path = getenv("ORBEATS_SOUND")) heard = fopen(path, "ab");
    return 1;
}
bool playSound(int, const int16_t* block) {
    if (heard) fwrite(block, 4, SOUND_BLOCK, heard);
    sleepMs(21);
    return true;
}
void closeSound(int) {
    if (heard) fclose(heard);
    heard = nullptr;
}

// What the PS4's installer would be asked goes to /data/installer.txt. $ORBEATS_INSTALLER is why it refuses.
static void note(const std::string& line) { writeFile("/data/installer.txt", readFile("/data/installer.txt", 1 << 20).value_or("") + line + "\n"); }
void installPackage(const std::string& path, const std::string& contentId, const std::string& name) {
    note(path + " | " + contentId + " | " + name);
    if (const char* why = getenv("ORBEATS_INSTALLER")) throw Refuse(why);
}
void closeApp() { note("closed"); }

int64_t unixTime() { return time(nullptr); }
int64_t milliseconds() {
    timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    return int64_t(now.tv_sec) * 1000 + now.tv_nsec / 1'000'000;
}
bool randomBytes(void* out, size_t size) { return getrandom(out, size, 0) == ssize_t(size); }
std::string resource(const char* name) {
    const char* folder = getenv("ORBEATS_ASSETS");
    return std::string(folder ? folder : "build/assets") + "/" + name;
}
std::vector<std::string> fallbackFonts() {
    const char* list = getenv("ORBEATS_FONTS");
    return list ? std::vector<std::string>{list} : std::vector<std::string>{};
}
void log(const std::string& line) { fprintf(stderr, "[app] %s\n", line.c_str()); }

}  // namespace orb::platform
