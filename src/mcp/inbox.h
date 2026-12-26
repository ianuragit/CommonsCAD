#pragma once
#include "commands/registry.h"
#include <atomic>
#include <condition_variable>
#include <deque>
#include <iostream>
#include <memory>
#include <mutex>
namespace cad {
// Only the input thread reads stdin. It owns no drawing objects. The main
// thread always dispatches requests and publishes results in arrival order.
class Inbox {
  public:
    struct Frame {
        QByteArray line;
        Value id;
        std::shared_ptr<std::atomic_bool> cancel;
    };

  private:
    std::mutex mutex;
    std::condition_variable ready;
    std::deque<Frame> queue;
    Value active;
    std::shared_ptr<std::atomic_bool> current;
    bool done = false;
    int status = 0;
    void finish(int code) {
        std::lock_guard lock(mutex);
        status = code;
        done = true;
        if (current)
            current->store(true);
        for (auto &f : queue)
            f.cancel->store(true);
        ready.notify_all();
    }
    void submit(QByteArray line) {
        auto msg = QJsonDocument::fromJson(line).object();
        auto id = msg.value("id");
        std::unique_lock lock(mutex);
        if (msg["jsonrpc"] == "2.0" && msg["method"] == "notifications/cancelled" &&
            id.isUndefined()) {
            auto request = msg["params"].toObject().value("requestId");
            if (!request.isDouble() && !request.isString())
                return;
            if (current && active == request)
                current->store(true);
            for (auto &f : queue)
                if (f.id == request)
                    f.cancel->store(true);
            return;
        }
        ready.wait(lock, [&] { return queue.size() < 8; });
        queue.push_back({std::move(line), id, std::make_shared<std::atomic_bool>(false)});
        ready.notify_all();
    }

  public:
    void read() {
        QByteArray line;
        char ch;
        while (std::cin.get(ch)) {
            if (ch == '\n') {
                submit(std::move(line));
                line.clear();
            } else {
                if (line.size() >= 1048576)
                    return finish(2);
                line.append(ch);
            }
        }
        finish(line.isEmpty() ? 0 : 2);
    }
    bool next(Frame &f) {
        std::unique_lock lock(mutex);
        current.reset();
        ready.wait(lock, [&] { return done || !queue.empty(); });
        if (queue.empty())
            return false;
        f = std::move(queue.front());
        queue.pop_front();
        current = f.cancel;
        active = f.id;
        ready.notify_all();
        return true;
    }
    int exitCode() const { return status; }
};
} // namespace cad
