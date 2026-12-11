#include <iostream>
#include <atomic>
#include <thread>
#include <vector>
#include <cmath>
#include <chrono>
#include <random>

using namespace std;

struct Position {
    double x;
    double y;
};

struct Node;

typedef std::atomic<Node*> AtomicNodePtr;
typedef Node* NodePtr;

struct Node {
    Position pos;
    AtomicNodePtr next_ptr;

    Node() : pos{ 0, 0 }, next_ptr(nullptr) {}
    Node(Position p) : pos(p), next_ptr(nullptr) {}
    Node(NodePtr ptr, Position p) : pos(p), next_ptr(ptr) {}
};

class LockFreeStack {
private:
    AtomicNodePtr mHead;

public:
    LockFreeStack() : mHead(nullptr) {}

    void push(Position pos) {
        NodePtr newNode = new Node(pos);
        NodePtr oldHead = mHead.load();

        newNode->next_ptr.store(oldHead);

        while (!mHead.compare_exchange_weak(oldHead, newNode)) {
            newNode->next_ptr.store(oldHead);
        }
    }

    NodePtr get_snapshot() {
        return mHead.load();
    }

    bool pop() {
        NodePtr oldHead = mHead.load();
        while (oldHead && !mHead.compare_exchange_weak(oldHead, oldHead->next_ptr.load())) {
        }
        if (oldHead) {
            delete oldHead;
            return true;
        }
        return false;
    }

    bool is_empty() {
        return mHead.load() == nullptr;
    }
};

LockFreeStack stack;
atomic<bool> keep_running(true);
const double STEP = 0.1; // Шаг по оси X
const double EPSILON = 1e-9; // Допуск

atomic<int> total_versions(0);
atomic<int> reader1_versions(0);
atomic<int> reader2_versions(0);
atomic<int> reader3_versions(0);
atomic<int> reader4_versions(0);

bool is_consistent(NodePtr current_head) {
    if (!current_head) return true;

    NodePtr curr = current_head;
    Position prev_pos = curr->pos;

    if (abs(prev_pos.y - (-(prev_pos.x * prev_pos.x) + 4 * prev_pos.x)) > EPSILON) return false;
    if (prev_pos.x < -EPSILON || prev_pos.x > 4.0 + EPSILON) return false;

    curr = curr->next_ptr.load();

    while (curr) {
        Position current_pos = curr->pos;

        double expected_y = -(current_pos.x * current_pos.x) + 4 * current_pos.x;
        if (abs(current_pos.y - expected_y) > EPSILON) return false;

        if (current_pos.x < -EPSILON || current_pos.x > 4.0 + EPSILON) return false;

        if (abs((prev_pos.x - current_pos.x) - STEP) > EPSILON) return false;

        prev_pos = current_pos;
        curr = curr->next_ptr.load();
    }
    return true;
}

void writer_thread() {
    int i = 0;
    while (keep_running) {
        for (i = 0; i <= 40 && keep_running; ++i) {
            double x = i * STEP;
            double y = -(x * x) + 4 * x;
            stack.push({ x, y });
            total_versions++;

            if (i % 5 == 0) {
                stack.pop();
            }
            this_thread::sleep_for(chrono::milliseconds(5));
        }
        for (int j = 0; j < 5 && keep_running; ++j) {
            stack.pop();
        }
    }
}

void reader_thread(int id, atomic<int>& counter) {
    while (keep_running) {
        NodePtr snapshot = stack.get_snapshot();
        if (snapshot) {
            if (!is_consistent(snapshot)) {
                cout << "ОШИБКА КОНСИСТЕНТНОСТИ в потоке " << id << endl;
            }
            counter++;
        }
        this_thread::sleep_for(chrono::milliseconds(10));
    }
}

int main() {
    setlocale(LC_ALL, "Russian");

    cout << "Старт стресс-теста Lock-Free стека" << endl;
    cout << "Шаг по X: " << STEP << ", Допуск (эпсилон): " << EPSILON << endl;

    thread writer(writer_thread);
    thread r1(reader_thread, 1, ref(reader1_versions));
    thread r2(reader_thread, 2, ref(reader2_versions));
    thread r3(reader_thread, 3, ref(reader3_versions));
    thread r4(reader_thread, 4, ref(reader4_versions));

    this_thread::sleep_for(chrono::seconds(10));
    keep_running = false;

    writer.join();
    r1.join();
    r2.join();
    r3.join();
    r4.join();

    cout << "\nРезультаты эксперимента" << endl;
    cout << "Всего версий создано писателем: " << total_versions << endl;
    cout << "Читатель 1 прочитал версий: " << reader1_versions << endl;
    cout << "Читатель 2 прочитал версий: " << reader2_versions << endl;
    cout << "Читатель 3 прочитал версий: " << reader3_versions << endl;
    cout << "Читатель 4 прочитал версий: " << reader4_versions << endl;

    while (stack.pop());

    cout << "Тест завершен." << endl;
    return 0;
}