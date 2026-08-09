#define FUSE_USE_VERSION 34

#include "driver.h"
#include <cerrno>
#include <cstring>
#include <spdlog/spdlog.h>
#include <fuse3/fuse.h>
#include <iostream>
#include <mutex>
#include <regex>
#include <poll.h>
#include <string>
#include <sys/types.h>
#include <unistd.h>
#include <unordered_map>

namespace {
const std::regex GPIO_PATTERN{"/gpio(\\d+)$"};
const std::regex VALUE_PATTERN{"/gpio(\\d+)/value$"};
const std::regex DIRECTION_PATTERN{"/gpio(\\d+)/direction$"};

const std::string EXPORT = "export";
const std::string UNEXPORT = "unexport";
const std::string EXPORT_PATH = "/export";
const std::string UNEXPORT_PATH = "/unexport";

std::mutex g_mutex;

/**
 * Poll state of one open file, keyed by the id stored in fuse_file_info::fh.
 */
struct Watcher {
    std::string path;
    fuse_pollhandle *handle = nullptr;
    bool ready = false;
};

std::unordered_map<uint64_t, Watcher> watchers;
uint64_t next_fh = 0;

void notify(const std::string &path) {
    for (auto &[fh, watcher] : watchers) {
        if (watcher.path == path) {
            watcher.ready = true;
            if (watcher.handle) {
                ::fuse_notify_poll(watcher.handle);
                ::fuse_pollhandle_destroy(watcher.handle);
                watcher.handle = nullptr;
            }
        }
    }
}

int do_getattr(const char *path, struct stat *st, fuse_file_info *) {
    std::lock_guard<std::mutex> lock{g_mutex};

    st->st_uid = getuid();
    st->st_gid = getgid();
    st->st_atime = time(NULL);
    st->st_mtime = time(NULL);

    std::string filename{path};
    auto &driver = ::gpio::Driver::get();

    if (filename == "/") {
        st->st_mode = S_IFDIR | 0755;
        // On Linux the number of links to a directory is always 2 + n, because of '.' and '..'
        st->st_nlink = 2;
        return 0;
    }

    if (filename == EXPORT_PATH || filename == UNEXPORT_PATH) {
        st->st_mode = S_IFREG | 0644;
        st->st_nlink = 1;
        st->st_size = 1024;
        return 0;
    }

    try {
        if (std::smatch match; std::regex_search(filename, match, GPIO_PATTERN)) {
            if (!driver.is_exported(std::stoi(match[1]))) {
                return -ENOENT;
            }
            st->st_mode = S_IFDIR | 0755;
            st->st_nlink = 2;
            return 0;
        } else if (std::smatch match; std::regex_search(filename, match, VALUE_PATTERN) ||
                                      std::regex_search(filename, match, DIRECTION_PATTERN)) {
            if (!driver.is_exported(std::stoi(match[1]))) {
                return -ENOENT;
            }
            st->st_mode = S_IFREG | 0644;
            st->st_nlink = 1;
            st->st_size = 1024;
            return 0;
        }
    } catch (...) {
        return -ENOENT;
    }

    return -ENOENT;
}

int do_readdir(const char *path, void *buffer, fuse_fill_dir_t filler,
               off_t offset, struct fuse_file_info *fi,
               enum fuse_readdir_flags flags) {
    std::lock_guard<std::mutex> lock{g_mutex};

    filler(buffer, ".", NULL, 0, FUSE_FILL_DIR_PLUS);
    filler(buffer, "..", NULL, 0, FUSE_FILL_DIR_PLUS);

    std::string filename{path};
    auto &driver = ::gpio::Driver::get();
    if (filename == "/") {
        filler(buffer, EXPORT.c_str(), NULL, 0, FUSE_FILL_DIR_PLUS);
        filler(buffer, UNEXPORT.c_str(), NULL, 0, FUSE_FILL_DIR_PLUS);
        for (auto pin : driver.get_pins()) {
            filler(buffer, ::fmt::format("gpio{}", pin).c_str(), NULL, 0, FUSE_FILL_DIR_PLUS);
        }
    } else if (std::smatch match; std::regex_search(filename, match, GPIO_PATTERN)) {
        filler(buffer, "value", NULL, 0, FUSE_FILL_DIR_PLUS);
        filler(buffer, "direction", NULL, 0, FUSE_FILL_DIR_PLUS);
    }

    return 0;
}

int do_read(const char *path, char *buffer, size_t size, off_t offset, struct fuse_file_info *fi) {
    std::lock_guard<std::mutex> lock{g_mutex};

    std::string filename{path};
    auto &driver = ::gpio::Driver::get();
    if (filename == EXPORT_PATH || filename == UNEXPORT_PATH) {
        memcpy(buffer, "", 0);
        return 0;
    }

    try {
        if (std::smatch match; std::regex_search(filename, match, VALUE_PATTERN)) {
            auto pin = std::stoi(match[1]);
            auto value = std::to_string(driver.get_value(pin));
            memcpy(buffer, value.c_str(), value.size());
            return value.size();
        } else if (std::smatch match; std::regex_search(filename, match, DIRECTION_PATTERN)) {
            auto pin = std::stoi(match[1]);
            auto value = ::gpio::to_string(driver.get_direction(pin));
            memcpy(buffer, value.c_str(), value.size());
            return value.size();
        }
    } catch (...) {
        return -ENOENT;
    }

    return -1;
}

int do_write(const char *path, const char *buffer, size_t size, off_t offset,
             struct fuse_file_info *fi) {
    std::lock_guard<std::mutex> lock{g_mutex};

    std::string filename{path};
    auto &driver = ::gpio::Driver::get();
    if (filename == EXPORT_PATH) {
        try {
            auto pin = std::stoi(std::string{buffer, buffer + size});
            driver.export_pin(pin);
            return size;
        } catch (...) {
            return -1;
        }
    } else if (filename == UNEXPORT_PATH) {
        try {
            auto pin = std::stoi(std::string{buffer, buffer + size});
            driver.unexport_pin(pin);
            return size;
        } catch (...) {
            return -1;
        }
    } else if (std::smatch match; std::regex_search(filename, match, VALUE_PATTERN)) {
        try {
            auto pin = std::stoi(match[1]);
            if (auto value = std::stoi(std::string{buffer, buffer + size}); driver.get_value(pin) != value) {
                driver.set_value(pin, value);
                notify(path);
            }
            return size;
        } catch (...) {
            return -1;
        }
    } else if (std::smatch match; std::regex_search(filename, match, DIRECTION_PATTERN)) {
        try {
            auto pin = std::stoi(match[1]);
            if (auto value = ::gpio::from_string(buffer, size); driver.get_direction(pin) != value) {
                driver.set_direction(pin, value);
                notify(path);
            }
            return size;
        } catch (...) {
            return -1;
        }
    }

    return -1;
}

int do_open(const char *path, struct fuse_file_info *fi) {
    std::lock_guard<std::mutex> lock{g_mutex};

    fi->fh = ++next_fh;
    watchers[fi->fh] = Watcher{path};

    return 0;
}

int do_release(const char *path, struct fuse_file_info *fi) {
    std::lock_guard<std::mutex> lock{g_mutex};

    if (auto it = watchers.find(fi->fh); it != watchers.end()) {
        if (it->second.handle) {
            ::fuse_pollhandle_destroy(it->second.handle);
        }
        watchers.erase(it);
    }

    return 0;
}

int do_poll(const char *path, struct fuse_file_info *fi,
            struct fuse_pollhandle *ph, unsigned *reventsp) {
    std::lock_guard<std::mutex> lock{g_mutex};

    auto it = watchers.find(fi->fh);
    if (it == watchers.end()) {
        if (ph != NULL) {
            ::fuse_pollhandle_destroy(ph);
        }
        return 0;
    }

    auto &watcher = it->second;
    if (ph != NULL) {
        if (watcher.handle) {
            ::fuse_pollhandle_destroy(watcher.handle);
        }
        watcher.handle = ph;
    }

    if (watcher.ready) {
        watcher.ready = false;
        *reventsp |= POLLIN;
    }

    return 0;
}
} // namespace

int main(int argc, char *argv[]) {
    fuse_args args = FUSE_ARGS_INIT(argc, argv);

    fuse_operations operations = {
        .getattr = do_getattr,
        .open = do_open,
        .read = do_read,
        .write = do_write,
        .release = do_release,
        .readdir = do_readdir,
        .poll = do_poll,
    };

    return fuse_main(argc, argv, &operations, NULL);
}
