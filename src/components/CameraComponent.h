#pragma once

#include "components/Component.h"
#include "math/Math.h"

namespace ge {

// Camera component (2D orthographic or 3D perspective). Consumed by the renderer/editor.
class CameraComponent : public Component {
public:
    CameraComponent();

    bool orthographic = true;
    float orthoSize = 10.0f;       // half-height in world units for 2D
    float fovY = 60.0f;            // degrees (3D)
    float nearZ = 0.1f;
    float farZ = 1000.0f;
    Vec4 clearColor{0.06f, 0.08f, 0.11f, 1.0f};
    bool primary = true;
};

} // namespace ge
