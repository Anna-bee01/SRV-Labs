#include <iostream>
#include <atomic>
#include <thread>
#include <vector>
#include <cmath>
#include <chrono>
#include <random>
#include <algorithm>
#include <string>
#include <cstdint>
#include <cstddef>
#include <iomanip>

#ifdef _WIN32
#include <windows.h>
#include <psapi.h>
#pragma comment(lib, "psapi.lib")
#else
#include <fstream>
#endif

using namespace std;

// Настройки теста
constexpr double STEP = 0.1;    // шаг по x: 4 / N, N = 40
constexpr int    N_STEPS = 40;     // число шагов: x = i * STEP, i = 0..40
constexpr double EPSILON = 1e-9;   // допуск сравнения координат
constexpr unsigned SEED = 42;     // seed генератора случайных чисел (для отчёта)
constexpr int    MAX_PRINTED_ERRORS = 10;   // печатаем не более 10 подробностей

struct Position {
    double x;
    double y;
};

struct Node;

typedef std::atomic<Node*>    AtomicNodePtr;
typedef std::atomic<uint64_t> AtomicVersion;
typedef Node* NodePtr;

struct Node {
    Position pos;
    NodePtr  next;
    uint64_t version;
    Node() : pos{ 0, 0 }, next(nullptr), version(0) {}
    explicit Node(Position p) : pos(p), next(nullptr), version(0) {}
};

struct VersionedHead {
    AtomicVersion version{ 0 };
    AtomicNodePtr  head{ nullptr };
};

class LockFreeStack {
private:
    VersionedHead stack_;
    AtomicVersion* subscribers_;
    size_t         subs_num_;
    std::vector<std::pair<NodePtr, uint64_t>> trash_;
    atomic<bool>   stop_flag_{ false };

    // Сборка мусора
    void update_trash(NodePtr old_node, uint64_t deletion_version) {
        trash_.push_back({ old_node, deletion_version });
        uint64_t min_version = UINT64_MAX;
        for (size_t i = 0; i < subs_num_; ++i) {
            uint64_t v = subscribers_[i].load();
            if (v == 0) continue;
            min_version = min(min_version, v);
        }
        for (size_t i = 0; i < trash_.size();) {
            if (trash_[i].second < min_version) {
                delete trash_[i].first;
                trash_.erase(trash_.begin() + i);
            }
            else {
                ++i;
            }
        }
    }

public:
    explicit LockFreeStack(size_t readers_num) : subs_num_(readers_num) {
        subscribers_ = new AtomicVersion[readers_num];
        for (size_t i = 0; i < readers_num; ++i) subscribers_[i].store(0);
    }

    ~LockFreeStack() {
        while (pop()) {}
        for (auto& t : trash_) delete t.first;
        trash_.clear();
        delete[] subscribers_;
    }

    // Подписка читателя + получение головы стека
    bool subscribe(const unsigned int& id, NodePtr& stack_ptr) {
        auto& sub = subscribers_[id];
        // Ждём, пока счётчик версий уйдёт вперёд от последней зафиксированной
        while (sub.load(memory_order_relaxed) == stack_.version.load(memory_order_relaxed)) {
            if (stop_flag_) return false;
        }
        uint64_t readed_version = sub.load();
        while (!sub.compare_exchange_strong(readed_version, stack_.version.load())) {
            if (stop_flag_) return false;
        }
        stack_ptr = stack_.head.load();
        return true;
    }

    void unsubscribe(const unsigned int& id) {
        subscribers_[id].store(0);
    }

    void push(Position pos) {
        NodePtr new_node = new Node(pos);
        new_node->next = stack_.head.load();
        new_node->version = stack_.version.load() + 1;
        stack_.head.store(new_node);
        ++(stack_.version);
    }

    bool pop() {
        NodePtr old_node = stack_.head.load();
        if (old_node == nullptr) return false;

        NodePtr new_first_node = old_node->next;
        stack_.head.store(new_first_node);
        ++(stack_.version);

        update_trash(old_node, stack_.version.load());
        return true;
    }

    uint64_t last_version() { return stack_.version.load(); }
    void stop() { stop_flag_.store(true); }
};

// Глобальные данные
LockFreeStack* g_stack = nullptr;
vector<atomic<int>> reader_versions;
atomic<bool>   keep_running(true);
atomic<int>    total_versions(0);
atomic<int>    total_errors(0);

// Мониторинг памяти
atomic<long long> mem_samples(0);
atomic<long long> mem_sum_kb(0);
atomic<long long> mem_max_kb(0);

size_t getRSS_KB() {
#ifdef _WIN32
    PROCESS_MEMORY_COUNTERS pmc{};
    if (GetProcessMemoryInfo(GetCurrentProcess(), &pmc, sizeof(pmc)))
        return static_cast<size_t>(pmc.WorkingSetSize / 1024);
    return 0;
#else
    std::ifstream f("/proc/self/statm");
    long total = 0, rss = 0;
    if (f >> total >> rss) return static_cast<size_t>(rss) * 4096 / 1024;
    return 0;
#endif
}

void memory_monitor_thread() {
    while (keep_running) {
        size_t kb = getRSS_KB();
        if (kb > 0) {
            mem_samples++;
            mem_sum_kb += (long long)kb;
            long long prev = mem_max_kb.load();
            while ((long long)kb > prev && !mem_max_kb.compare_exchange_weak(prev, (long long)kb)) {}
        }
        this_thread::sleep_for(chrono::milliseconds(100));
    }
}

// Проверка консистентности
// Возвращает пустую строку, если снимок консистентен, иначе - описание нарушения.
string check_snapshot(NodePtr current_head) {
    if (current_head == nullptr) return "";

    NodePtr curr = current_head;
    Position prev_pos = curr->pos;

    if (!std::isfinite(prev_pos.x) || !std::isfinite(prev_pos.y))
        return "неконечные координаты";
    if (std::fabs(prev_pos.y - (-(prev_pos.x * prev_pos.x) + 4 * prev_pos.x)) > EPSILON)
        return "точка не на параболе";
    if (prev_pos.x < -EPSILON || prev_pos.x > 4.0 + EPSILON)
        return "x вне диапазона [0, 4]";

    curr = curr->next;
    while (curr != nullptr) {
        Position cur_pos = curr->pos;

        if (!std::isfinite(cur_pos.x) || !std::isfinite(cur_pos.y))
            return "неконечные координаты";
        if (std::fabs(cur_pos.y - (-(cur_pos.x * cur_pos.x) + 4 * cur_pos.x)) > EPSILON)
            return "точка не на параболе";
        if (cur_pos.x < -EPSILON || cur_pos.x > 4.0 + EPSILON)
            return "x вне диапазона [0, 4]";
        if (std::fabs((prev_pos.x - cur_pos.x) - STEP) > EPSILON)
            return "нарушен постоянный шаг";

        prev_pos = cur_pos;
        curr = curr->next;
    }
    return "";
}

// Писатель
// Инвариант: n == текущее число точек в стеке == индекс следующей точки x.
// Фаза добавления: генерируем точки до вершины x = 4.0 (индекс 40).
// Внутри фазы изредка случайно удаляем 1..3 точки (откат вершины, дыр нет:
// следующий push повторит тот же x). У вершины удаляем случайное 1..5 точек,
// после чего генерация продолжается от новой вершины.
void writer_thread() {
    long n = 0;
    mt19937 rng(SEED);
    uniform_int_distribution<int> dist_gap(3, 8);   // через сколько пушей случайный поп
    uniform_int_distribution<int> dist_pop_mid(1, 3);
    uniform_int_distribution<int> dist_pop_top(1, 5);

    while (keep_running) {
        int next_random_pop = dist_gap(rng);

        // Фаза добавления: от текущей вершины до x = 4.0
        while (n <= N_STEPS && keep_running) {
            double x = n * STEP;
            g_stack->push({ x, -(x * x) + 4 * x });
            total_versions++;
            ++n;

            if (--next_random_pop == 0 && keep_running) {
                int k = dist_pop_mid(rng);
                for (int j = 0; j < k && keep_running; ++j) {
                    if (g_stack->pop()) {          // пустой стек не меняется
                        total_versions++;
                        --n;                       // вершина откатывается
                    }
                }
                next_random_pop = dist_gap(rng);
            }
            this_thread::sleep_for(chrono::milliseconds(5));
        }
        if (!keep_running) break;

        // Достигли вершины x = 4.0: удаляем 1..5 точек, продолжаем от новой вершины
        int k = dist_pop_top(rng);
        for (int j = 0; j < k && keep_running; ++j) {
            if (g_stack->pop()) {
                total_versions++;
                --n;
            }
        }
    }
}

// Читатель
void reader_thread(int id) {
    atomic<int>& my_versions = reader_versions[id];
    while (keep_running) {
        NodePtr snapshot = nullptr;
        if (g_stack->subscribe(id, snapshot)) {
            uint64_t ver = g_stack->last_version();
            string err = check_snapshot(snapshot);
            if (!err.empty()) {
                int printed = total_errors++;
                if (printed < MAX_PRINTED_ERRORS) {
                    NodePtr curr = snapshot;
                    double x1 = curr ? curr->pos.x : 0, y1 = curr ? curr->pos.y : 0;
                    double x2 = 0, y2 = 0;
                    if (curr && curr->next) { x2 = curr->next->pos.x; y2 = curr->next->pos.y; }
                    cout << "ОШИБКА КОНСИСТЕНТНОСТИ: читатель " << id
                        << ", версия " << ver
                        << ", причина: " << err
                        << " (голова: x=" << x1 << " y=" << y1
                        << ", след.: x=" << x2 << " y=" << y2 << ")" << endl;
                }
            }
            my_versions++;
            g_stack->unsubscribe(id);
        }
        this_thread::sleep_for(chrono::milliseconds(10));
    }
}

int main(int argc, char* argv[]) {
#ifdef _WIN32
    setlocale(LC_ALL, "Russian");
#endif

    int duration_sec = (argc > 1) ? atoi(argv[1]) : 10;
    int num_readers = (argc > 2) ? atoi(argv[2]) : 4;
    if (num_readers < 1) num_readers = 1;
    if (duration_sec < 1) duration_sec = 1;

    reader_versions = vector<atomic<int>>(num_readers);
    for (auto& v : reader_versions) v.store(0);

    g_stack = new LockFreeStack(num_readers);

    cout << "Стресс-тест" << endl;
    cout << "Парабола y = 4x - x^2 на [0, 4], шаг по X: " << STEP
        << ", допуск (epsilon): " << EPSILON << endl;
    cout << "Читателей: " << num_readers
        << ", продолжительность: " << duration_sec << " с, seed: " << SEED << endl;
    cout << "Старт эксперимента" << endl;

    thread writer(writer_thread);
    thread mem_mon(memory_monitor_thread);
    vector<thread> readers;
    readers.reserve(num_readers);
    for (int i = 0; i < num_readers; ++i) readers.emplace_back(reader_thread, i);

    this_thread::sleep_for(chrono::seconds(duration_sec));
    keep_running = false;
    g_stack->stop();

    writer.join();
    mem_mon.join();
    for (auto& t : readers) t.join();

    long long samples = mem_samples.load();
    cout << fixed << setprecision(1);
    cout << "\nРезультаты эксперимента" << endl;
    cout << "Всего версий создано писателем: " << total_versions.load() << endl;
    for (int i = 0; i < num_readers; ++i)
        cout << "Читатель " << (i + 1) << " прочитал версий: " << reader_versions[i].load() << endl;
    cout << "Ошибок консистентности: " << total_errors.load()
        << (total_errors.load() > MAX_PRINTED_ERRORS ? " (подробности первых 10 выше)" : "") << endl;
    if (samples > 0) {
        cout << "Память: средняя " << (double)mem_sum_kb.load() / samples
            << " КБ, пиковая " << mem_max_kb.load() << " КБ (выборок: " << samples << ")" << endl;
    }

    delete g_stack;
    cout << "Тест завершён." << endl;
    return 0;
}
