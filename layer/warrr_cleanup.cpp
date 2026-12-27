// APK-side cleanup of stale app data from older builds.
//
// The mod APK is often replaced with `adb install -r`, which keeps the old
// app data (stale mod files, caches, old preferences).  The installer script
// used to paper over that with adb uninstall + rm, but the APK itself should
// do a clean-install-equivalent wipe once after every APK replacement.  The
// layer runs inside the game process with the game's own UID, so it can
// remove the app's private and external data.  A fingerprint of the running
// base.apk gates the cleanup: unchanged APK -> no-op, replaced APK -> wipe
// once and record the new fingerprint.
#include "warrr_layer.h"

#include <dirent.h>
#include <fcntl.h>
#include <pthread.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cerrno>
#include <cstdio>
#include <cstring>
#include <string>

namespace {

std::string process_package() {
    char buf[256] = {};
    int fd = open("/proc/self/cmdline", O_RDONLY | O_CLOEXEC);
    if (fd >= 0) {
        ssize_t n = read(fd, buf, sizeof(buf) - 1);
        close(fd);
        if (n > 0) {
            buf[n] = 0;
            std::string p(buf);
            const size_t colon = p.find(':');
            if (colon != std::string::npos) p.resize(colon);
            if (!p.empty() && p.find('.') != std::string::npos) return p;
        }
    }
    return "com.sef.THEWARRR";
}

std::string base_apk_path() {
    FILE* f = fopen("/proc/self/maps", "r");
    if (!f) return {};
    char line[1024];
    std::string firstApk;
    while (fgets(line, sizeof(line), f)) {
        char* slash = strchr(line, '/');
        if (!slash) continue;
        std::string path(slash);
        while (!path.empty() && (path.back() == '\n' || path.back() == '\r')) path.pop_back();
        if (path.size() < 5 || path.compare(path.size() - 4, 4, ".apk") != 0) continue;
        if (path.find("/base.apk") != std::string::npos) {
            fclose(f);
            return path;
        }
        if (firstApk.empty()) firstApk = path;
    }
    fclose(f);
    return firstApk;
}

std::string apk_fingerprint(const std::string& apk) {
    char buf[1024];
    if (!apk.empty()) {
        struct stat st{};
        if (stat(apk.c_str(), &st) == 0) {
            snprintf(buf, sizeof(buf), "%s|%lld|%lld|%lld|%llu",
                     apk.c_str(), (long long)st.st_size, (long long)st.st_mtime,
                     (long long)st.st_ino, (unsigned long long)st.st_dev);
            return buf;
        }
        return apk;
    }
    // Extremely unlikely fallback (maps unreadable): still distinguish builds.
    snprintf(buf, sizeof(buf), "fallback|%s|%s", __DATE__, __TIME__);
    return buf;
}

std::string read_small_file(const std::string& path) {
    FILE* f = fopen(path.c_str(), "r");
    if (!f) return {};
    char buf[1200] = {};
    size_t n = fread(buf, 1, sizeof(buf) - 1, f);
    fclose(f);
    buf[n] = 0;
    while (n > 0 && (buf[n - 1] == '\n' || buf[n - 1] == '\r')) buf[--n] = 0;
    return std::string(buf);
}

bool write_small_file(const std::string& path, const std::string& value) {
    int fd = open(path.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
    if (fd < 0) return false;
    const ssize_t n = write(fd, value.c_str(), value.size());
    fsync(fd);
    close(fd);
    return n == (ssize_t)value.size();
}

// Recursively delete path without following symlinks.  Returns true when the
// path no longer exists.
bool remove_tree(const std::string& path) {
    struct stat st{};
    if (lstat(path.c_str(), &st) != 0) return errno == ENOENT;
    if (!S_ISDIR(st.st_mode)) return unlink(path.c_str()) == 0 || errno == ENOENT;

    DIR* d = opendir(path.c_str());
    if (!d) return false;
    bool ok = true;
    struct dirent* e = nullptr;
    while ((e = readdir(d)) != nullptr) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
        if (!remove_tree(path + "/" + e->d_name)) ok = false;
    }
    closedir(d);
    if (rmdir(path.c_str()) != 0 && errno != ENOENT) ok = false;
    return ok;
}

int clear_dir_contents(const std::string& path) {
    DIR* d = opendir(path.c_str());
    if (!d) return 0;
    int removed = 0;
    struct dirent* e = nullptr;
    while ((e = readdir(d)) != nullptr) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
        if (remove_tree(path + "/" + e->d_name)) removed++;
    }
    closedir(d);
    return removed;
}

void wipe_external_root(const std::string& root, int* removed) {
    if (removed) *removed += clear_dir_contents(root);
}

void do_cleanup_once() {
    static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
    pthread_mutex_lock(&lock);

    const std::string pkg = process_package();
    if (pkg != "com.sef.THEWARRR") {
        pthread_mutex_unlock(&lock);
        return;
    }
    const std::string internalRoot = "/data/user/0/" + pkg;
    const std::string filesDir = internalRoot + "/files";
    const std::string markerPath = filesDir + "/.warrr_cleanup_state";
    const std::string fingerprint = apk_fingerprint(base_apk_path());

    if (read_small_file(markerPath) == fingerprint) {
        pthread_mutex_unlock(&lock);
        return;
    }

    int removed = 0;
    // Internal app data.  Keep the lib symlink (native libraries come from the
    // new APK) and keep the directory nodes themselves; remove everything else.
    DIR* root = opendir(internalRoot.c_str());
    if (root) {
        struct dirent* e = nullptr;
        while ((e = readdir(root)) != nullptr) {
            if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
            if (!strcmp(e->d_name, "lib") || !strcmp(e->d_name, "code_cache")) continue;
            const std::string path = internalRoot + "/" + e->d_name;
            struct stat st{};
            if (lstat(path.c_str(), &st) == 0 && S_ISDIR(st.st_mode)) {
                removed += clear_dir_contents(path);
            } else if (!remove_tree(path)) {
                // best effort
            } else {
                removed++;
            }
        }
        closedir(root);
    }

    // External app storage (Android/data, Android/obb, Android/media).  The
    // game owns these directories, so clear their contents; leaving the top
    // directory in place avoids fighting scoped-storage parent rules.
    const char* volumes[] = { "/storage/emulated/0", "/sdcard" };
    const char* kinds[] = { "data", "obb", "media" };
    for (const char* vol : volumes) {
        for (const char* kind : kinds) {
            wipe_external_root(std::string(vol) + "/Android/" + kind + "/" + pkg, &removed);
        }
    }

    mkdir(filesDir.c_str(), 0700);
    const bool wrote = write_small_file(markerPath, fingerprint);
    warrr_log("self-cleanup: package=%s removed=%d marker=%s apk=%s",
              pkg.c_str(), removed, wrote ? "ok" : "FAILED",
              fingerprint.c_str());
    pthread_mutex_unlock(&lock);
}

} // namespace

void warrr_self_cleanup_once() {
    static pthread_once_t once = PTHREAD_ONCE_INIT;
    pthread_once(&once, do_cleanup_once);
}
