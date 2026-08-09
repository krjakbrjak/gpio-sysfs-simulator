#define FUSE_USE_VERSION 34

#include "driver.h"
#include <cerrno>
#include <cstdint>
#include <cstring>
#include <ctime>
#include <fuse3/fuse.h>
#include <mutex>
#include <poll.h>
#include <regex>
#include <spdlog/cfg/env.h>
#include <spdlog/spdlog.h>
#include <string>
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

/**
 * Poll state of one open file, keyed by the id stored in fuse_file_info::fh.
 */
struct Watcher {
    std::string path;
    fuse_pollhandle *handle = nullptr;
    bool ready = false;
};

/**
 * Passed to fuse_main() as user data and available in every filesystem
 * operation via fuse_get_context()->private_data.
 */
struct Context {
    std::mutex mutex;
    ::gpio::Driver driver;
    std::unordered_map<uint64_t, Watcher> watchers;
    uint64_t next_fh = 0;
};

Context &get_context() {
    return *static_cast<Context *>(::fuse_get_context()->private_data);
}

void notify(Context &context, const std::string &path) {
    for (auto &[fh, watcher] : context.watchers) {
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
    auto &context = get_context();
    std::lock_guard<std::mutex> lock{context.mutex};

    st->st_uid = getuid();
    st->st_gid = getgid();
    st->st_atime = time(NULL);
    st->st_mtime = time(NULL);

    std::string filename{path};
    auto &driver = context.driver;

    if (filename == "/") {
        st->st_mode = S_IFDIR | 0755;
        // On Linux the number of links to a directory is always 2 + n, because of '.' and '..'
        st->st_nlink = 2;
        return 0;
    }

    if (filename == EXPORT_PATH || filename == UNEXPORT_PATH) {
        st->st_mode = S_IFREG | 0644;
        st->st_nlink = 1;
        st->st_size = 0;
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
        } else if (std::smatch match; std::regex_search(filename, match, VALUE_PATTERN)) {
            auto pin = std::stoi(match[1]);
            if (!driver.is_exported(pin)) {
                return -ENOENT;
            }
            st->st_mode = S_IFREG | 0644;
            st->st_nlink = 1;
            st->st_size = std::to_string(driver.get_value(pin)).size();
            return 0;
        } else if (std::smatch match; std::regex_search(filename, match, DIRECTION_PATTERN)) {
            auto pin = std::stoi(match[1]);
            if (!driver.is_exported(pin)) {
                return -ENOENT;
            }
            st->st_mode = S_IFREG | 0644;
            st->st_nlink = 1;
            st->st_size = ::gpio::to_string(driver.get_direction(pin)).size();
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
    auto &context = get_context();
    std::lock_guard<std::mutex> lock{context.mutex};

    filler(buffer, ".", NULL, 0, FUSE_FILL_DIR_PLUS);
    filler(buffer, "..", NULL, 0, FUSE_FILL_DIR_PLUS);

    std::string filename{path};
    auto &driver = context.driver;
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
    auto &context = get_context();
    std::lock_guard<std::mutex> lock{context.mutex};

    std::string filename{path};
    auto &driver = context.driver;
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

    return -ENOENT;
}

int do_write(const char *path, const char *buffer, size_t size, off_t offset,
             struct fuse_file_info *fi) {
    auto &context = get_context();
    std::lock_guard<std::mutex> lock{context.mutex};

    std::string filename{path};
    auto &driver = context.driver;
    if (filename == EXPORT_PATH) {
        try {
            auto pin = std::stoi(std::string{buffer, buffer + size});
            if (pin < 0) {
                spdlog::warn("Cannot export pin {}: invalid pin number", pin);
                return -EINVAL;
            }
            if (driver.is_exported(pin)) {
                spdlog::warn("Cannot export pin {}: already exported", pin);
                return -EBUSY;
            }
            driver.export_pin(pin);
            spdlog::info("Exported pin {}", pin);
            return size;
        } catch (...) {
            spdlog::warn("Invalid write to export");
            return -EINVAL;
        }
    } else if (filename == UNEXPORT_PATH) {
        try {
            auto pin = std::stoi(std::string{buffer, buffer + size});
            if (pin < 0 || !driver.is_exported(pin)) {
                spdlog::warn("Cannot unexport pin {}: not exported", pin);
                return -EINVAL;
            }
            driver.unexport_pin(pin);
            spdlog::info("Unexported pin {}", pin);
            return size;
        } catch (...) {
            spdlog::warn("Invalid write to unexport");
            return -EINVAL;
        }
    } else if (std::smatch match; std::regex_search(filename, match, VALUE_PATTERN)) {
        try {
            auto pin = std::stoi(match[1]);
            if (!driver.is_exported(pin)) {
                return -ENOENT;
            }
            if (driver.get_direction(pin) == ::gpio::Direction::Input) {
                spdlog::warn("Cannot set value of pin {}: configured as input", pin);
                return -EPERM;
            }
            if (auto value = std::stoi(std::string{buffer, buffer + size}); driver.get_value(pin) != value) {
                driver.set_value(pin, value);
                spdlog::debug("Pin {} value set to {}", pin, value);
                notify(context, path);
            }
            return size;
        } catch (...) {
            spdlog::warn("Invalid value written to {}", filename);
            return -EINVAL;
        }
    } else if (std::smatch match; std::regex_search(filename, match, DIRECTION_PATTERN)) {
        try {
            auto pin = std::stoi(match[1]);
            if (!driver.is_exported(pin)) {
                return -ENOENT;
            }
            if (auto value = ::gpio::from_string(buffer, size); driver.get_direction(pin) != value) {
                driver.set_direction(pin, value);
                spdlog::debug("Pin {} direction set to {}", pin, ::gpio::to_string(value));
                notify(context, path);
            }
            return size;
        } catch (...) {
            spdlog::warn("Invalid direction written to {}", filename);
            return -EINVAL;
        }
    }

    return -ENOENT;
}

int do_open(const char *path, struct fuse_file_info *fi) {
    auto &context = get_context();
    std::lock_guard<std::mutex> lock{context.mutex};

    fi->fh = ++context.next_fh;
    context.watchers[fi->fh] = Watcher{path};

    return 0;
}

int do_release(const char *path, struct fuse_file_info *fi) {
    auto &context = get_context();
    std::lock_guard<std::mutex> lock{context.mutex};

    if (auto it = context.watchers.find(fi->fh); it != context.watchers.end()) {
        if (it->second.handle) {
            ::fuse_pollhandle_destroy(it->second.handle);
        }
        context.watchers.erase(it);
    }

    return 0;
}

int do_poll(const char *path, struct fuse_file_info *fi,
            struct fuse_pollhandle *ph, unsigned *reventsp) {
    auto &context = get_context();
    std::lock_guard<std::mutex> lock{context.mutex};

    auto it = context.watchers.find(fi->fh);
    if (it == context.watchers.end()) {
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
        // POLLPRI | POLLERR is how the real sysfs signals GPIO edges
        *reventsp |= POLLIN | POLLPRI | POLLERR;
    }

    return 0;
}
} // namespace

int main(int argc, char *argv[]) {
    // Log level is configurable via SPDLOG_LEVEL, e.g. SPDLOG_LEVEL=debug
    spdlog::cfg::load_env_levels();

    fuse_operations operations = {
        .getattr = do_getattr,
        .open = do_open,
        .read = do_read,
        .write = do_write,
        .release = do_release,
        .readdir = do_readdir,
        .poll = do_poll,
    };

    Context context;
    return fuse_main(argc, argv, &operations, &context);
}
