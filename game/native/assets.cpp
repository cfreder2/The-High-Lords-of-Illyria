#include "assets.h"

#include <webp/decode.h>

#include <condition_variable>
#include <cstdio>
#include <cmath>
#include <deque>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <map>
#include <mutex>
#include <sstream>
#include <thread>

#include "../render/model_files.h"

// The page's entry point for what has been fetched (game/app/models.cpp).
extern "C" {
int illyria_model_loaded(int kind, const uint8_t* mesh, int meshBytes, const uint8_t* rgba, int width, int height);
}

namespace illyria::native {

namespace {

std::string root;

std::string join(const std::string& a, const std::string& b) { return (std::filesystem::path(a) / b).string(); }

struct Pixels {
    uint8_t* rgba = nullptr;
    int w = 0, h = 0;
    ~Pixels() { WebPFree(rgba); }
    bool decode(const std::vector<uint8_t>& data) {
        rgba = WebPDecodeRGBA(data.data(), data.size(), &w, &h);  // straight alpha, top row first, as the page's canvas gives it
        return rgba != nullptr;
    }
};

// One thread does the reading and decoding; finished work waits for the main thread.
std::mutex lock;
std::condition_variable wake;
std::deque<std::function<void()>> todo;      // on the thread
std::deque<std::function<void()>> finished;  // for the main thread
std::thread worker;
bool quitting = false;

void work() {
    for (;;) {
        std::function<void()> job;
        {
            std::unique_lock<std::mutex> l(lock);
            wake.wait(l, [] { return quitting || !todo.empty(); });
            if (quitting) return;
            job = std::move(todo.front());
            todo.pop_front();
        }
        job();
    }
}

void post(std::function<void()> job) {
    std::lock_guard<std::mutex> l(lock);
    if (!worker.joinable()) worker = std::thread(work);
    todo.push_back(std::move(job));
    wake.notify_one();
}

void deliver(std::function<void()> job) {
    std::lock_guard<std::mutex> l(lock);
    finished.push_back(std::move(job));
}

void loadModel(int kind) {
    if (kind < 0 || kind >= static_cast<int>(std::size(illyria::game::kModelFiles))) return;
    const std::string name = illyria::game::kModelFiles[kind];
    auto mesh = std::make_shared<std::vector<uint8_t>>();
    std::vector<uint8_t> file;
    auto px = std::make_shared<Pixels>();
    if (!readFile(join(root, "models/" + name + ".bin"), *mesh) || !readFile(join(root, "models/" + name + ".webp"), file) || !px->decode(file)) {
        std::fprintf(stderr, "model %s: not read\n", name.c_str());
        return;
    }
    deliver([=] {
        if (!illyria_model_loaded(kind, mesh->data(), static_cast<int>(mesh->size()), px->rgba, px->w, px->h))
            std::fprintf(stderr, "model %s rejected\n", name.c_str());
    });
}

}  // namespace

bool findAssets(const std::vector<std::string>& candidates) {
    for (const std::string& dir : candidates) {
        std::error_code ec;
        if (!dir.empty() && std::filesystem::exists(join(dir, "sfx/sounds.json"), ec)) {
            root = std::filesystem::absolute(dir).lexically_normal().string();
            return true;
        }
    }
    return false;
}

const std::string& assetRoot() { return root; }

bool readFile(const std::string& path, std::vector<uint8_t>& out) {
    std::ifstream f(path, std::ios::binary);
    if (!f) return false;
    out.assign(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
    return true;
}

bool readText(const std::string& path, std::string& out) {
    std::ifstream f(path, std::ios::binary);
    if (!f) return false;
    std::ostringstream s;
    s << f.rdbuf();
    out = s.str();
    return true;
}

void requestModel(int kind) {
    post([=] { loadModel(kind); });
}

void pumpAssets() {
    std::function<void()> job;
    {
        std::lock_guard<std::mutex> l(lock);
        if (finished.empty()) return;
        job = std::move(finished.front());
        finished.pop_front();
    }
    job();
}

void stopAssets() {
    {
        std::lock_guard<std::mutex> l(lock);
        quitting = true;
        wake.notify_one();
    }
    if (worker.joinable()) worker.join();
}

}  // namespace illyria::native
