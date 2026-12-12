#include <iostream>
#include <atomic>
#include <thread>
#include <vector>
#include <cmath>
#include <chrono>
#include <random>
#include <algorithm>

using namespace std;

struct Position {
    double x;
    double y;
};

struct Node;

typedef std::atomic<Node*> AtomicNodePtr;
typedef std::atomic<uint64_t> AtomicVersion;
typedef Node* NodePtr;

struct Node {
    Position pos;
    NodePtr next;
    uint64_t version;
    Node() : pos{ 0, 0 }, next(nullptr), version(0) {}
    Node(Position p) : pos(p), next(nullptr), version(0) {}
};

struct VersionedHead {
    AtomicVersion version{ 0 };
    AtomicNodePtr head{ nullptr };
};

class LockFreeStack {
private:
    VersionedHead stack_;
    AtomicVersion* subscribers_;
    size_t subs_num_;
    vector<NodePtr> trash_;
    atomic<bool> stop_flag_{ false };

    // Сборщик мусора
    void update_trash(NodePtr old_node) {
        trash_.push_back(old_node);
        uint64_t min_version = UINT64_MAX;
        for (size_t i = 0; i < subs_num_; ++i) {
            auto version = subscribers_[i].load();
            if (version == 0) continue;
            min_version = min(min_version, version);
        }
        for (size_t i = 0; i < trash_.size();) {
            if (trash_[i]->version < min_version) {
                delete trash_[i];
                trash_.erase(trash_.begin() + i);
            }
            else {
                ++i;
            }
        }
    }

public:
    LockFreeStack(size_t readers_num) : subs_num_(readers_num) {
        subscribers_ = new AtomicVersion[readers_num];
        for (size_t i = 0; i < readers_num; ++i) {
            subscribers_[i].store(0);
        }
    }

    ~LockFreeStack() {
        while (pop()); // удаляем все элементы
        for (auto& node : trash_) delete node;
        delete[] subscribers_;
    }

    // Подписка читателя
    bool subscribe(const unsigned int& id, NodePtr& stack_ptr) {
        auto& sub = subscribers_[id];
        while (sub.load(memory_order_relaxed) == stack_.version.load(memory_order_relaxed)) {
            if (stop_flag_) return false;
        }
        auto readed_version = sub.load();
        while (!sub.compare_exchange_strong(readed_version, stack_.version.load())) {
            if (stop_flag_) return false;
        }
        stack_ptr = stack_.head.load();
        return true;
    }

    void unsubscribe(const unsigned int& id) {
        subscribers_[id].store(0);
    }

    // Добавление
    void push(Position pos) {
        NodePtr new_node = new Node(pos);
        new_node->next = stack_.head.load();
        new_node->version = stack_.version.load() + 1;
        stack_.head.store(new_node);
        ++(stack_.version);
    }

    // Удаление
    bool pop() {
        NodePtr old_node = stack_.head.load();
        if (old_node == nullptr) return false;

        NodePtr new_first_node = old_node->next;
        if (new_first_node != nullptr) {
            new_first_node->version = stack_.version.load() + 1;
        }
        stack_.head.store(new_first_node);
        ++(stack_.version);

        update_trash(old_node);
        return true;
    }

    uint64_t last_version() {
        return stack_.version.load();
    }

    void stop() { stop_flag_.store(true); }
};

LockFreeStack* g_stack;
atomic<bool> keep_running(true);
const double STEP = 0.1;
const double EPSILON = 1e-9;

atomic<int> total_versions(0);
atomic<int> reader_versions[4];

bool is_consistent(NodePtr current_head) {
    if (!current_head) return true;
    NodePtr curr = current_head;
    Position prev_pos = curr->pos;
    if (abs(prev_pos.y - (-(prev_pos.x * prev_pos.x) + 4 * prev_pos.x)) > EPSILON) return false;
    if (prev_pos.x < -EPSILON || prev_pos.x > 4.0 + EPSILON) return false;
    curr = curr->next;
    while (curr) {
        Position current_pos = curr->pos;
        double expected_y = -(current_pos.x * current_pos.x) + 4 * current_pos.x;
        if (abs(current_pos.y - expected_y) > EPSILON) return false;
        if (current_pos.x < -EPSILON || current_pos.x > 4.0 + EPSILON) return false;
        if (abs((prev_pos.x - current_pos.x) - STEP) > EPSILON) return false;
        prev_pos = current_pos;
        curr = curr->next;
    }
    return true;
}

void writer_thread() {
    int i = 0;
    while (keep_running) {
        for (i = 0; i <= 40 && keep_running; ++i) {
            double x = i * STEP;
            double y = -(x * x) + 4 * x;
            g_stack->push({ x, y });
            total_versions++;
            if (i % 5 == 0) g_stack->pop();
            this_thread::sleep_for(chrono::milliseconds(5));
        }
        for (int j = 0; j < 5 && keep_running; ++j) g_stack->pop();
    }
}

void reader_thread(int id) {
    while (keep_running) {
        NodePtr snapshot = nullptr;
        if (g_stack->subscribe(id, snapshot)) {
            if (snapshot && !is_consistent(snapshot)) {
                cout << "ОШИБКА КОНСИСТЕНТНОСТИ в потоке " << id << endl;
            }
            reader_versions[id]++;
            g_stack->unsubscribe(id);
        }
        this_thread::sleep_for(chrono::milliseconds(10));
    }
}

int main() {
    setlocale(LC_ALL, "Russian");

    // Создаем стек с 4 читателями
    g_stack = new LockFreeStack(4);

    cout << "Старт стресс-теста" << endl;
    cout << "Шаг по X: " << STEP << ", Допуск (эпсилон): " << EPSILON << endl;

    thread writer(writer_thread);
    vector<thread> readers;
    for (int i = 0; i < 4; ++i) readers.emplace_back(reader_thread, i);

    this_thread::sleep_for(chrono::seconds(10));
    keep_running = false;
    g_stack->stop();

    writer.join();
    for (auto& t : readers) t.join();

    cout << "\nРезультаты эксперимента" << endl;
    cout << "Всего версий создано писателем: " << total_versions << endl;
    for (int i = 0; i < 4; ++i) {
        cout << "Читатель " << (i + 1) << " прочитал версий: " << reader_versions[i] << endl;
    }

    delete g_stack;
    cout << "Тест завершен." << endl;
    return 0;
}