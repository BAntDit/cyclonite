
#ifndef CYCLONITE_SYSTEMS_SYSTEM_BASE_H
#define CYCLONITE_SYSTEMS_SYSTEM_BASE_H

#include <future>

namespace cyclonite::systems {
class SystemBase
{
public:
    SystemBase() noexcept
      : waitForPrevSystem_{ true }
      , waitForPrevStage_{ true }
    {
    }

    [[nodiscard]] auto waitForPrevSystem() const -> bool { return waitForPrevSystem_; }

    [[nodiscard]] auto waitForPrevSystem() -> bool& { return waitForPrevSystem_; }

    [[nodiscard]] auto waitForPrevStage() const -> bool { return waitForPrevStage_; }

    [[nodiscard]] auto waitForPrevStage() -> bool& { return waitForPrevStage_; }

protected:
    void awaitPrevExecution(std::shared_future<void>& prevSystemFuture, std::shared_future<void>& prevStageFuture);

private:
    bool waitForPrevSystem_;
    bool waitForPrevStage_;
};
}

#endif // CYCLONITE_SYSTEMS_SYSTEM_BASE_H
