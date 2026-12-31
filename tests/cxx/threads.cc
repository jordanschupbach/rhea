// Threads, variables of each thread, and objects that are made when they are first used.
#include <atomic>
#include <condition_variable>
#include <cstdio>
#include <future>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

static std::atomic<int> made{0}, gone{0};
struct Mine { int n; Mine() : n(0) { ++made; } ~Mine() { gone += n; } };
static thread_local Mine mine;
static thread_local const int *where = &mine.n;
struct Slow { int k; Slow() { std::this_thread::sleep_for(std::chrono::milliseconds(20)); k = ++made; } };
static Slow &shared() { static Slow s; return s; }
static int work(int k) { for (int i = 0; i < k; i++) mine.n++; return where == &mine.n ? mine.n : -1; }

int main() {
    std::vector<std::thread> t;
    int got[4];
    for (int i = 0; i < 4; i++) t.emplace_back([&, i] { got[i] = work(i + 1); });
    for (auto &x : t) x.join();
    std::printf("%d %d %d %d, %d made, %d gone\n", got[0], got[1], got[2], got[3], made.load(), gone.load());
    std::vector<std::future<int>> f;
    for (int i = 0; i < 6; i++) f.push_back(std::async(std::launch::async, [] { return shared().k; }));
    for (auto &x : f) std::printf("%d ", x.get());
    std::mutex m; std::condition_variable cv; std::string box; bool ready = false;
    std::thread giver([&] { std::lock_guard<std::mutex> l(m); box = "delivered"; ready = true; cv.notify_one(); });
    { std::unique_lock<std::mutex> l(m); cv.wait(l, [&] { return ready; }); std::printf("%s\n", box.c_str()); }
    giver.join();
    auto bad = std::async(std::launch::async, []() -> int { throw std::string("from a thread"); });
    try { bad.get(); } catch (const std::string &s) { std::printf("%s\n", s.c_str()); }
    std::once_flag once; int n = 0;
    for (int i = 0; i < 3; i++) std::call_once(once, [](int *p, int k) { *p += k; }, &n, 5);
    std::printf("%d\n", n);
}
