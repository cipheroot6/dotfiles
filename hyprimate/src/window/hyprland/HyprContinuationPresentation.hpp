#pragma once

#include <array>
#include <memory>

#include "shader/ContinuationHost.hpp"
#include "shader/ContinuationConsumer.hpp"
#include "window/ContinuationBroker.hpp"

class CHyprContinuationOutput;

// Compositor-thread driver for the private source-free continuation witness.
// The output owns callback registration and must outlive this driver.
class CHyprContinuationPresentation final : public hyprimate::shader::ContinuationCallbacks {
  public:
    explicit CHyprContinuationPresentation(CHyprContinuationOutput &) noexcept;
    ~CHyprContinuationPresentation() override;

    bool supports(const hyprimate::shader::ContinuationDeclaration &) const noexcept override;
    void on_acquired(const hyprimate::animation::SubmissionWitness &, hyprimate::animation::Admission) noexcept override;
    void on_plan(const hyprimate::animation::SubmissionWitness &, hyprimate::shader::ContinuationPlanStage) noexcept override;
    void on_body(const hyprimate::animation::SubmissionWitness &, hyprimate::animation::WindowId) noexcept override;
    void on_draw(const hyprimate::animation::SubmissionWitness &, std::uint64_t, std::span<const hyprimate::Box>) noexcept override;
    void on_end(const hyprimate::animation::SubmissionWitness &) noexcept override;
    void on_composed(const hyprimate::animation::CompositionReceipt &) noexcept override;
    void on_queued(const hyprimate::animation::SubmissionWitness &, std::uint64_t) noexcept override;
    void on_result(const hyprimate::animation::CommitReceipt &) noexcept override;
    void on_revoked(const hyprimate::animation::SubmissionWitness &) noexcept override;
    void on_scope_revoked(const hyprimate::animation::ScopedContinuation &) noexcept override;

  private:
    struct Scope {
        hyprimate::animation::ScopedContinuation id;
        std::shared_ptr<hyprimate::shader::WindowProgram> program;
        hyprimate::shader::ContinuationConsumer consumer;
        hyprimate::animation::SubmissionWitness witness{};
        std::uint64_t token = 0, post_token = 0;
        hyprimate::shader::ContinuationPlacement post_placement = hyprimate::shader::ContinuationPlacement::PostWindows;
        bool attempted = false, composed = false, drawn = false, post_drawn = false, drop = false;
        bool reported_draw = false, reported_commit = false;
        Scope(CHyprContinuationOutput &, hyprimate::animation::ScopedContinuation,
            std::shared_ptr<hyprimate::shader::WindowProgram>);
    };
    struct Dispatch;
    enum class Phase { Idle, Acquired, Planned, Composed, Settled, Revoked };
    struct Submission {
        hyprimate::animation::SubmissionWitness witness{};
        Phase phase = Phase::Idle;
        std::optional<std::uint64_t> commit_id;
        bool clean = false, post_wallpaper_planned = false, post_windows_planned = false;
    };

    Submission *find_output(std::uint64_t monitor) noexcept;
    Submission *find_submission(const hyprimate::animation::SubmissionWitness &) noexcept;
    bool has_scope(hyprimate::animation::OutputEpoch) const noexcept;
    bool retire_output(hyprimate::animation::OutputEpoch) noexcept;
    void retire(Scope &) noexcept;
    void drain() noexcept;

    static constexpr auto MAX_SCOPES = hyprimate::animation::ContinuationBroker::MAX_AGGREGATES;
    CHyprContinuationOutput &m_output;
    std::array<std::unique_ptr<Scope>, MAX_SCOPES> m_scopes{};
    std::array<Submission, MAX_SCOPES> m_submissions{};
    std::uint64_t m_next_token = 0;
    unsigned m_dispatch_depth = 0;
    bool m_stopping = false;
};
