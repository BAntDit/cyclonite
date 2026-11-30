
#include "systemBase.h"

namespace cyclonite::systems 
{
void SystemBase::awaitPrevExecution(std::shared_future<void>& prevSystemFuture,
                                    std::shared_future<void>& prevStageFuture)
{
    if (waitForPrevStage() && prevStageFuture.valid()) {
        prevStageFuture.get();
    }

    if (waitForPrevSystem() && prevSystemFuture.valid()) {
        prevSystemFuture.get();
    }
}
}
