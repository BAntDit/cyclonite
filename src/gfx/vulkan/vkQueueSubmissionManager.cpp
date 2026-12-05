//
// Created by anton on 10/7/25.
//

#include "vkQueueSubmissionManager.h"
#include "gfx/device.h"
#include "gfx/queueSubmission.h"
#include "multithreading/executor.h"
#include "multithreading/taskManager.h"
#include <algorithm>

#if defined(GFX_DRIVER_VULKAN)
namespace cyclonite::gfx::vulkan {
QueueSubmissionManager::QueueSubmissionManager(Device* device)
  : device_{ device }
  , signalPool_{}
  , queueSubmissionRingMap_{}
  , completedFrames_{}
  , currentFrameSubmissions_{}
  , currentFrameNumber_{ 1 }
{
}

namespace {
auto getPurposeBits(multithreading::Purpose purpose) -> multithreading::PurposeBits
{
    assert(purpose != multithreading::Purpose::General);
    return multithreading::Executor::threadExecutor().taskManager().getExecutorPurposeBits(purpose);
}
}

auto QueueSubmissionManager::acquireSignal(uint64_t signalInitialValue) -> core::ResourceSharedRef
{
    auto acquireSignalTask = [this, signalInitialValue]() -> core::ResourceSharedRef {
        auto result = core::ResourceSharedRef{};
        if (!signalPool_.empty()) {
            result = signalPool_.back();
            signalPool_.pop_back();
        } else {
            assert(device_ != nullptr);
            result = device_->createSignal(gfx::SignalType::TIMELINE, signalInitialValue);
        }
        return result;
    };

    return multithreading::Executor::threadExecutor().taskManager().strandTask(acquireSignalTask).get();
}

void QueueSubmissionManager::returnSignal(core::ResourceSharedRef const& signal)
{
    auto returnSignalTask = [this, signal = signal]() -> void { signalPool_.push_back(signal); };
    multithreading::Executor::threadExecutor().taskManager().strandTask(returnSignalTask).get();
}

auto QueueSubmissionManager::acquireQueueSubmission(multithreading::Purpose purpose,
                                                    CommandPoolFlagBits flags,
                                                    uint16_t priorityGroup) -> core::ResourceSharedRef
{
    auto acquireQueueSubmissionTask = [purpose, flags, priorityGroup, this]() -> core::ResourceSharedRef {
        assert(device_ != nullptr);

        assert(purpose != multithreading::Purpose::General);
        auto queueFamilyIndex = uint32_t{ 0 };

        switch (purpose) {
            case multithreading::Purpose::Render:
                queueFamilyIndex = device_->graphicsQueueFamilyIndex();
                break;
            case multithreading::Purpose::Compute:
                queueFamilyIndex = device_->computeQueueFamilyIndex();
                break;
            case multithreading::Purpose::Transfer:
                queueFamilyIndex = device_->transferQueueFamilyIndex();
                break;
            default:
                assert(false);
        }

        auto purposeBits = getPurposeBits(purpose);

        auto it = queueSubmissionRingMap_.find(purposeBits.value, queueFamilyIndex, priorityGroup, flags.value);
        if (it == queueSubmissionRingMap_.end()) {
            auto [newIt, success] = queueSubmissionRingMap_.add(
              queue_submission_ring_t{}, purposeBits.value, queueFamilyIndex, priorityGroup, flags.value);

            if (!success) {
                throw std::runtime_error("failed to emplace new queue submission ring");
            }

            it = newIt;
        }

        auto&& [_, submissions] = *it;
        auto& submissionRef = submissions[currentFrameNumber_ % config_t::queue_submission_ring_size_v];

        if (submissionRef.valid()) {
            auto& submission = submissionRef.as<gfx::QueueSubmission>();
            if (submission.isPending()) {
                auto submissionFrame = submission.waitOnCpu();
                if (flags.test(gfx::CommandPoolFlags::TRANSIENT)) {
                    assert(submission.isExecutable());
                    submission.reset();
                }

                if (auto completionIt =
                      completedFrames_.find(purposeBits.value, queueFamilyIndex, priorityGroup, flags.value);
                    completionIt != completedFrames_.end()) {
                    auto& [k, completedFrame] = *completionIt;
                    completedFrame = submissionFrame;
                } else {
                    [[maybe_unused]] auto [newIt, success] = completedFrames_.add(
                      submissionFrame, purposeBits.value, queueFamilyIndex, priorityGroup, flags.value);
                    assert(success);
                }
            } // if pending
        } else { // new submission
            submissionRef = device_->createQueueSubmission(queueFamilyIndex, flags);
        }

        {
            auto* completedFrame = completedFrames_.at(purposeBits.value, queueFamilyIndex, priorityGroup, flags.value);
            auto& submission = submissionRef.as<type_traits::platform_implementation_t<gfx::QueueSubmission>>();
            submission.setFrameIndices(currentFrameNumber_, completedFrame == nullptr ? 0 : *completedFrame);
        }

        auto [newIt, success] =
          currentFrameSubmissions_.add(submissionRef, purposeBits.value, queueFamilyIndex, priorityGroup, flags.value);
        assert(success);

        return submissionRef;
    };

    auto queueSubmissionRef = core::ResourceSharedRef{};
    if (multithreading::Executor::threadExecutor().matchesPurpose(purpose)) {
        queueSubmissionRef = acquireQueueSubmissionTask();
    } else {
        queueSubmissionRef = multithreading::TaskManager::submitTask(acquireQueueSubmissionTask, purpose).get();
    }

    return queueSubmissionRef;
}

auto QueueSubmissionManager::getSubmission(multithreading::Purpose purpose,
                                           CommandPoolFlagBits flags,
                                           uint16_t priorityGroup) -> core::ResourceSharedRef
{
    auto getQueueSubmissionTask = [purpose, flags, priorityGroup, this]() -> core::ResourceSharedRef {
        assert(purpose != multithreading::Purpose::General);
        auto queueFamilyIndex = uint32_t{ 0 };

        switch (purpose) {
            case multithreading::Purpose::Render:
                queueFamilyIndex = device_->graphicsQueueFamilyIndex();
                break;
            case multithreading::Purpose::Compute:
                queueFamilyIndex = device_->computeQueueFamilyIndex();
                break;
            case multithreading::Purpose::Transfer:
                queueFamilyIndex = device_->transferQueueFamilyIndex();
                break;
            default:
                assert(false);
        }

        auto purposeBits = getPurposeBits(purpose);

        auto it = currentFrameSubmissions_.find(purposeBits.value, queueFamilyIndex, priorityGroup, flags.value);

        auto submissionRef = core::ResourceSharedRef{};

        if (it == currentFrameSubmissions_.end()) {
            submissionRef = acquireQueueSubmission(purpose, flags, priorityGroup);
        } else {
            auto [_, currentSubmissionRef] = *it;
            submissionRef = currentSubmissionRef;
        }

        return submissionRef;
    };

    auto queueSubmissionRef = core::ResourceSharedRef{};
    if (multithreading::Executor::threadExecutor().matchesPurpose(purpose)) {
        queueSubmissionRef = getQueueSubmissionTask();
    } else {
        queueSubmissionRef = multithreading::TaskManager::submitTask(getQueueSubmissionTask, purpose).get();
    }

    return queueSubmissionRef;
}

auto QueueSubmissionManager::completedFrameNumber(multithreading::Purpose purpose,
                                                  CommandPoolFlagBits flags,
                                                  uint16_t priorityGroup) const -> uint64_t
{
    auto getCompletedFrameIndexTask = [purpose, flags, priorityGroup, this]() -> uint64_t {
        assert(purpose != multithreading::Purpose::General);

        assert(device_ != nullptr);

        auto queueFamilyIndex = uint32_t{ 0 };

        switch (purpose) {
            case multithreading::Purpose::Render:
                queueFamilyIndex = device_->graphicsQueueFamilyIndex();
                break;
            case multithreading::Purpose::Compute:
                queueFamilyIndex = device_->computeQueueFamilyIndex();
                break;
            case multithreading::Purpose::Transfer:
                queueFamilyIndex = device_->transferQueueFamilyIndex();
                break;
            default:
                assert(false);
        }

        auto purposeBits = getPurposeBits(purpose);

        auto* completedFramePtr = completedFrames_.at(purposeBits.value, queueFamilyIndex, priorityGroup, flags.value);

        return (completedFramePtr == nullptr) ? int64_t{ 0 } : *completedFramePtr;
    };

    auto completedFrame = std::numeric_limits<uint64_t>::max();
    if (multithreading::Executor::threadExecutor().matchesPurpose(purpose)) {
        completedFrame = getCompletedFrameIndexTask();
    } else {
        completedFrame = multithreading::TaskManager::submitTask(getCompletedFrameIndexTask, purpose).get();
    }

    return completedFrame;
}

void QueueSubmissionManager::flush()
{
    auto actualSubmissions =
      std::array<std::pair<core::ResourceSharedRef, uint16_t>, config_t::max_queue_submission_ring_count_v>{};
    auto actualSubmissionCount = size_t{ 0 };

    std::ranges::fill(actualSubmissions.begin(),
                      actualSubmissions.end(),
                      std::pair{ core::ResourceSharedRef{}, std::numeric_limits<uint16_t>::max() });

    for (auto&& [keys, submissions] : queueSubmissionRingMap_) {
        auto&& [_0, _1, priority, flags] = keys;
        auto& submissionRef = submissions[currentFrameNumber_ % config_t::queue_submission_ring_size_v];

        if (!submissionRef.valid()) {
            continue;
        }

        auto& submission = submissionRef.as<gfx::QueueSubmission>();
        if (!submission.isExecutable()) {
            continue;
        }
        actualSubmissions[actualSubmissionCount++] = std::pair{ submissionRef, priority };
    }

    std::ranges::sort(actualSubmissions, [](auto& a, auto& b) -> bool {
        auto& [_1, priority1] = a;
        auto& [_2, priority2] = b;

        return priority1 < priority2;
    });

    for (auto i = size_t{ 0 }; i < actualSubmissionCount; ++i) {
        auto& [submissionRef, _] = actualSubmissions[i];

        assert(submissionRef.valid());
        auto& submission = submissionRef.as<gfx::QueueSubmission>();

        assert(submission.isExecutable());
        submission.submit();
    }

    currentFrameSubmissions_.clear();
    currentFrameNumber_++;
}

void QueueSubmissionManager::reset()
{
    for (auto& [_0, submissions] : queueSubmissionRingMap_) {
        for (auto& submissionRef : submissions) {
            if (!submissionRef.valid()) {
                continue;
            }
            auto& submission = submissionRef.as<gfx::QueueSubmission>();
            auto submissionPurpose = submission.purpose();

            multithreading::TaskManager::submitTask(
              [&]() -> void {
                  if (submission.isPending())
                      submission.waitOnCpu();

                  submission.reset();
              },
              submissionPurpose)
              .get();
        }

        submissions.fill(core::ResourceSharedRef{});
    }

    queueSubmissionRingMap_.clear();
    signalPool_.clear();
    completedFrames_.clear();
}
}
#endif
