#include "mrt3_stream.h"

#ifdef __APPLE__
#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cmath>
#include <csignal>
#include <cstring>
#include <fcntl.h>
#include <spawn.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <sys/wait.h>
#include <unistd.h>

extern char** environ;

namespace {
using namespace std::chrono_literals;

// Apple Silicon and the MLX process both use little-endian uint32 lengths
// and interleaved float32 samples. The socket is private to this app and child.
bool transfer(int fd, void* data, size_t bytes, bool sending) {
    auto p = static_cast<char*>(data);
    while (bytes) {
        ssize_t n = sending ? send(fd, p, bytes, 0) : recv(fd, p, bytes, 0);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) return false;
        p += n;
        bytes -= n;
    }
    return true;
}

bool receive(int fd, std::string& body) {
    uint32_t size = 0;
    if (!transfer(fd, &size, sizeof size, false) || !size || size > 65536) return false;
    body.resize(size);
    return transfer(fd, body.data(), size, false);
}

bool request(int fd, char tag, void* data, size_t size, std::string& reply) {
    if (size > 1024 * 1024) return false;
    uint32_t length = uint32_t(size + 1);
    return transfer(fd, &length, sizeof length, true) && transfer(fd, &tag, 1, true)
        && transfer(fd, data, size, true) && receive(fd, reply);
}

bool timeouts(int fd, int seconds) {
    timeval t{seconds, 0};
    return !setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &t, sizeof t)
        && !setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &t, sizeof t);
}

int launch(const std::string& python, const std::string& script, int socketFd, pid_t& pid, bool cue = false) {
    posix_spawn_file_actions_t actions;
    posix_spawnattr_t attr;
    int rc = posix_spawn_file_actions_init(&actions);
    if (rc) return rc;
    rc = posix_spawnattr_init(&attr);
    if (!rc) {
        // Avoid inheriting unrelated device, file or network descriptors.
        rc = posix_spawnattr_setflags(&attr, POSIX_SPAWN_CLOEXEC_DEFAULT);
        if (cue) {
            if (!rc) rc = posix_spawn_file_actions_adddup2(&actions, socketFd, 0);
            if (!rc) rc = posix_spawn_file_actions_adddup2(&actions, socketFd, 1);
        } else {
            if (!rc) rc = posix_spawn_file_actions_adddup2(&actions, socketFd, 3);
            if (!rc) rc = posix_spawn_file_actions_addopen(&actions, 0, "/dev/null", O_RDONLY, 0);
            if (!rc) rc = posix_spawn_file_actions_addopen(&actions, 1, "/dev/null", O_WRONLY, 0);
        }
        if (!rc) rc = posix_spawn_file_actions_addopen(&actions, 2, "/dev/null", O_WRONLY, 0);
        char* argv[] = {const_cast<char*>(python.c_str()), const_cast<char*>("-B"), const_cast<char*>("-u"),
                        const_cast<char*>(script.c_str()), nullptr};
        if (!rc) rc = posix_spawn(&pid, python.c_str(), &actions, &attr, argv, environ);
        posix_spawnattr_destroy(&attr);
    }
    posix_spawn_file_actions_destroy(&actions);
    return rc;
}
} // namespace

// A separate short-lived process keeps Cue off both the audio thread and
// the generation worker. Only a single, bounded JSON line crosses each way.
std::string runCue(const std::string& python, const std::string& script, std::string request) {
    int pair[2];
    if (request.size() > 16384 || socketpair(AF_UNIX, SOCK_STREAM, 0, pair)) return {};
    int yes = 1;
    pid_t pid;
    bool ok = !setsockopt(pair[0], SOL_SOCKET, SO_NOSIGPIPE, &yes, sizeof yes)
        && timeouts(pair[0], 3) && !launch(python, script, pair[1], pid, true);
    ::close(pair[1]);
    if (!ok) { ::close(pair[0]); return {}; }
    request.push_back('\n');
    ok = transfer(pair[0], request.data(), request.size(), true);
    shutdown(pair[0], SHUT_WR);
    std::string result;
    int status = 0;
    // Cue outputs one short answer. Bound the wait even if an import hangs.
    for (int i = 0; ok && i < 300; ++i) {
        const pid_t r = waitpid(pid, &status, WNOHANG);
        if (r < 0 && errno != EINTR) { ::close(pair[0]); return {}; }
        if (r == pid) {
            char buf[4096];
            if (WIFEXITED(status) && !WEXITSTATUS(status)) {
                auto count = recv(pair[0], buf, sizeof buf, MSG_DONTWAIT);
                if (count > 0 && count < (ssize_t)sizeof buf && buf[count - 1] == '\n')
                    result.assign(buf, count);
            }
            ::close(pair[0]);
            return result;
        }
        std::this_thread::sleep_for(10ms);
    }
    ::close(pair[0]);
    kill(pid, SIGTERM);
    std::thread([pid] { while (waitpid(pid, nullptr, 0) < 0 && errno == EINTR) {} }).detach();
    return {};
}

bool Mrt3Stream::open(const std::string& python, const std::string& script, std::string& error) {
    close();
    int pair[2];
    if (socketpair(AF_UNIX, SOCK_STREAM, 0, pair)) {
        error = "MRT3 socket unavailable";
        return false;
    }
    fd_ = pair[0];
    int yes = 1;
    if (fcntl(fd_, F_SETFD, FD_CLOEXEC) || setsockopt(fd_, SOL_SOCKET, SO_NOSIGPIPE, &yes, sizeof yes)
        || !timeouts(fd_, 90)) {
        error = "MRT3 socket setup failed";
        ::close(pair[1]);
        close();
        return false;
    }
    pid_t pid;
    int rc = launch(python, script, pair[1], pid);
    ::close(pair[1]);
    if (rc) {
        error = std::string("Cannot start MRT3 Python: ") + std::strerror(rc);
        close();
        return false;
    }
    child_ = pid;
    std::string reply;
    if (!receive(fd_, reply) || reply != "READY" || !timeouts(fd_, 15)) {
        error = reply.compare(0, 6, "ERROR ") == 0 ? reply.substr(6, 256) : "MRT3 worker did not start";
        close();
        return false;
    }
    input_.head = input_.tail = 0;
    output_.head = output_.tail = 0;
    frameMs = ahead = 0;
    dropped = 0;
    failed = exiting_ = false;
    worker_ = std::thread(&Mrt3Stream::run, this);
    return true;
}

void Mrt3Stream::close() {
    stop();
    exiting_ = true;
    if (fd_ >= 0) shutdown(fd_, SHUT_RDWR);  // unblock a worker waiting for a reply
    if (worker_.joinable()) worker_.join();
    if (fd_ >= 0) ::close(fd_);
    fd_ = -1;
    if (child_ > 0) {
        // EOF asks the Python helper to exit. Give it time to release the model.
        const pid_t pid = child_;
        child_ = -1;
        for (int i = 0; i < 100; ++i) {
            pid_t r = waitpid(pid, nullptr, WNOHANG);
            if (r == pid || (r < 0 && errno != EINTR)) return;
            if (i == 50) kill(pid, SIGTERM);
            std::this_thread::sleep_for(10ms);
        }
        // Never hold the UI on a stuck driver. This waiter owns no AVA objects.
        std::thread([pid] { while (waitpid(pid, nullptr, 0) < 0 && errno == EINTR) {} }).detach();
    }
}

void Mrt3Stream::start() { dropped = 0; epoch_.fetch_or(1); }
void Mrt3Stream::stop() {
    if (epoch_.load() & 1) epoch_.fetch_add(1);
    ahead = 0;
}
void Mrt3Stream::reset() { epoch_.fetch_add(uint64_t(1) << 32); }

void Mrt3Stream::setStyle(const std::string& json) {
    std::lock_guard<std::mutex> lock(styleLock_);
    pendingStyle_ = json;
}

void Mrt3Stream::run() {
    bool styled = false;
    auto lastStyle = std::chrono::steady_clock::now();
    uint64_t resets = epoch_.load() >> 32;
    std::string reply;
    while (!exiting_) {
        const auto first = input_.tail.load();
        const auto next = output_.head.load();
        if (first == input_.head.load() || next - output_.tail.load() == capacity) {
            std::this_thread::sleep_for(1ms);
            continue;
        }
        Block& in = input_.at(first);
        const uint64_t epoch = in.epoch;
        if (epoch != epoch_.load()) {
            input_.tail.store(first + 1);
            continue;
        }

        if (resets != epoch >> 32) {
            if (!request(fd_, 'R', nullptr, 0, reply) || reply != "OK") break;
            resets = epoch >> 32;
        }
        // A moving fader can publish several blends during a stall. Prioritize
        // overdue guide audio, then apply just the newest blend once caught up.
        const auto t = std::chrono::steady_clock::now();
        std::string style;
        if (!styled || input_.head.load() - first <= 2 || t - lastStyle >= 250ms) {
            std::lock_guard<std::mutex> lock(styleLock_);
            style.swap(pendingStyle_);
        }
        if (!style.empty()) {
            if (!request(fd_, 'S', style.data(), style.size(), reply) || reply != "OK") break;
            styled = true;
            lastStyle = t;
        }
        if (!styled) {
            std::this_thread::sleep_for(1ms);
            continue;
        }
        if (epoch != epoch_.load()) continue;
        if (!request(fd_, 'A', in.lr, sizeof in.lr, reply) || reply.size() != sizeof in.lr) break;
        frameMs = std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - t).count();
        input_.tail.store(first + 1);
        if (epoch != epoch_.load()) continue;
        Block& out = output_.at(next);
        out.epoch = epoch;
        std::memcpy(out.lr, reply.data(), sizeof out.lr);
        if (!std::all_of(out.lr, out.lr + frames * 2, [](float x){ return std::isfinite(x); })) break;
        output_.head.store(next + 1);
    }
    if (!exiting_) failed = true;
}

bool Mrt3Stream::read(float* L, float* R, int n) {
    if (n <= 0) return false;
    auto silence = [&] {
        std::fill_n(L, n, 0.0f);
        std::fill_n(R, n, 0.0f);
        return false;
    };
    const auto epoch = epoch_.load();
    if (!(epoch & 1) || failed) return silence();
    if (epoch != audioEpoch_) {
        audioEpoch_ = epoch;
        filled_ = used_ = 0;
        primed_ = false;
        fade_ = 0;
    }

    // Submit dry frames first. Even during startup the model needs this clock.
    for (int i = 0; i < n;) {
        const auto h = input_.head.load();
        if (h - input_.tail.load() == capacity) { ++dropped; break; }
        Block& in = input_.at(h);
        const int count = std::min(n - i, frames - filled_);
        for (int end = i + count; i < end; ++i, ++filled_) {
            in.lr[2 * filled_] = L[i];
            in.lr[2 * filled_ + 1] = R[i];
        }
        if (filled_ == frames) {
            in.epoch = epoch;
            input_.head.store(h + 1);
            filled_ = 0;
        }
    }

    auto tail = output_.tail.load();
    const auto head = output_.head.load();
    while (tail < head && output_.at(tail).epoch != epoch) {
        ++tail;
        used_ = 0;
    }
    output_.tail.store(tail);
    const int available = int(head - tail) * frames - used_;
    ahead = float(available) / 48000;
    if (available < n || (!primed_ && available < 8 * frames)) {
        if (primed_) {
            ++dropped;
            // Retire late guide frames rather than adding another full prefill
            // to mic latency on every recovery. Preserve the musical context.
            auto expected = epoch;
            epoch_.compare_exchange_strong(expected, epoch + 2);
        }
        primed_ = false;
        fade_ = 0;
        return silence();
    }
    primed_ = true;
    for (int i = 0; i < n;) {
        const Block& out = output_.at(tail);
        const int count = std::min(n - i, frames - used_);
        for (int end = i + count; i < end; ++i, ++used_) {
            fade_ = std::min(1.0f, fade_ + 1.0f / 240.0f);
            const float gain = std::min(fade_, float(available - i) / 240.0f);
            L[i] = out.lr[2 * used_] * gain;
            R[i] = out.lr[2 * used_ + 1] * gain;
        }
        if (used_ == frames) {
            used_ = 0;
            output_.tail.store(++tail);
        }
    }
    ahead = float(available - n) / 48000;
    return epoch == epoch_.load() ? true : silence();
}
#endif
