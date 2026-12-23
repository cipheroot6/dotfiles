#pragma once

#include <cstdint>

namespace hyprimate::perf {
    // Only pairs callback boundaries; it does not perform GL or clock operations.
    class OutputTimingPair {
      public:
        enum class Result { Ready, Empty, Stale, Unmatched, NonNormal, Context };

        [[nodiscard]] std::uint64_t monitor() const noexcept { return m_monitor; }
        [[nodiscard]] std::uint64_t session() const noexcept { return m_session; }
        bool preempt() noexcept {
            if (!m_monitor) return false;
            clear();
            return true;
        }
        void clear() noexcept { m_monitor = m_session = 0; m_normal = false; }
        void start(std::uint64_t monitor, std::uint64_t session) noexcept {
            m_monitor = monitor;
            m_session = session;
            m_normal = false;
        }
        Result begin(std::uint64_t monitor, std::uint64_t session, bool normal) noexcept {
            if (!m_monitor) return Result::Empty;
            if (session != m_session) { clear(); return Result::Stale; }
            if (monitor != m_monitor || !normal || m_normal) {
                clear();
                return Result::NonNormal;
            }
            m_normal = true;
            return Result::Ready;
        }
        Result post(std::uint64_t monitor, std::uint64_t session) noexcept {
            if (!m_monitor) return Result::Empty;
            if (session != m_session) { clear(); return Result::Stale; }
            if (monitor != m_monitor || !m_normal) { clear(); return Result::Unmatched; }
            return Result::Ready;
        }
        Result finish(bool context_valid) noexcept {
            if (!m_monitor) return Result::Empty;
            clear();
            return context_valid ? Result::Ready : Result::Context;
        }
        bool remove(std::uint64_t monitor) noexcept {
            if (!m_monitor || m_monitor != monitor) return false;
            clear();
            return true;
        }
      private:
        std::uint64_t m_monitor = 0, m_session = 0;
        bool m_normal = false;
    };
}
