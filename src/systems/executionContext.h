
#ifndef CYCLONITE_SYSTEMS_EXECUTION_CONTEXT_H
#define CYCLONITE_SYSTEMS_EXECUTION_CONTEXT_H

#include "composition/renderComposition.h"

namespace cyclonite::systems {
struct ExecutionContext
{
    uint64_t frameNUmber;
    core::ResourceSharedRef sceneRef;
    composition::RenderComposition* renderComposition;
};
}

#endif // CYCLONITE_SYSTEMS_EXECUTION_CONTEXT_H
