#pragma once

#include <condition_variable>
#include <cstddef>
#include <deque>
#include <mutex>
#include <utility>

namespace player::core {

// push 的失败原因：调用方需要区分“正常关闭”和“强制中止”
enum class PushResult {
    Ok,
    Closed,
    Aborted
};

// 有界阻塞队列：生产者满则等待，消费者空则等待。
// 纯 C++，不依赖 Qt / FFmpeg，方便后续在 Linux 下配合 TSan 验证。
//
// 关闭语义：
//   close() —— 生产者宣布结束：不再接受 push，但队列里剩余元素仍可被 pop 完
//   abort() —— 强制停止：唤醒所有等待者，push/pop 立即失败，并丢弃剩余元素
// 两者都会唤醒所有阻塞中的线程，用于安全退出工作线程。
template <typename T>
class BoundedQueue {
public:
    explicit BoundedQueue(std::size_t capacity)
        : m_capacity(capacity > 0 ? capacity : 1)
    {
    }

    BoundedQueue(const BoundedQueue&) = delete;
    BoundedQueue& operator=(const BoundedQueue&) = delete;

    // 阻塞直到有空间。成功返回 Ok；abort/close 时返回对应原因。
    PushResult push(T value)
    {
        std::unique_lock<std::mutex> lock(m_mutex);
        m_cv.wait(lock, [this] {
            return m_aborted || m_closed || m_queue.size() < m_capacity;
        });
        if (m_aborted) {
            return PushResult::Aborted;
        }
        if (m_closed) {
            return PushResult::Closed;
        }
        m_queue.push_back(std::move(value));
        lock.unlock();
        m_cv.notify_all();
        return PushResult::Ok;
    }

    // 阻塞直到有元素。成功返回 true；abort 或 close 且队列已空时返回 false。
    bool pop(T& out)
    {
        std::unique_lock<std::mutex> lock(m_mutex);
        m_cv.wait(lock, [this] {
            return m_aborted || m_closed || !m_queue.empty();
        });
        if (m_aborted || m_queue.empty()) {
            return false;
        }
        out = std::move(m_queue.front());
        m_queue.pop_front();
        lock.unlock();
        m_cv.notify_all();
        return true;
    }

    // 非阻塞取一个元素，用于 UI 线程轮询，绝不能卡住事件循环。
    bool tryPop(T& out)
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (m_aborted || m_queue.empty()) {
            return false;
        }
        out = std::move(m_queue.front());
        m_queue.pop_front();
        m_cv.notify_all();   // 释放了一个空位，唤醒可能阻塞在 push 的生产者
        return true;
    }

    // 生产者声明不再 push；消费者仍可取完剩余元素
    void close()
    {
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            m_closed = true;
        }
        m_cv.notify_all();
    }

    // 强制唤醒所有等待者并丢弃剩余元素
    void abort()
    {
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            m_aborted = true;
            m_queue.clear();
        }
        m_cv.notify_all();
    }

    // 复用队列前重置（必须保证没有线程在访问）
    void reset()
    {
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            m_aborted = false;
            m_closed = false;
            m_queue.clear();
        }
        m_cv.notify_all();
    }

    std::size_t size() const
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        return m_queue.size();
    }

    std::size_t capacity() const { return m_capacity; }

    bool isClosed() const
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        return m_closed;
    }

    bool isAborted() const
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        return m_aborted;
    }

private:
    mutable std::mutex      m_mutex;
    std::condition_variable m_cv;
    std::deque<T>           m_queue;
    std::size_t             m_capacity;
    bool                    m_closed = false;
    bool                    m_aborted = false;
};

}  // namespace player::core
