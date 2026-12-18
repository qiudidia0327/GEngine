#pragma once

#include "components/Component.h"
#include "math/Math.h"
#include "resource/ResourceHandle.h"

#include <string>

namespace ge {

// 3D mesh renderer component (OBJ mesh + tint).
class MeshComponent : public Component {
public:
    MeshComponent();

    std::string meshPath;                // relative to project root
    Vec4 color{1.0f, 1.0f, 1.0f, 1.0f};  // RGBA tint
    bool visible = true;

    void OnAttach() override;
    void OnDetach() override;

    void SetMesh(const std::string& path);
    MeshData* GetMesh() const { return m_mesh.Get(); }
    bool HasMesh() const { return m_mesh.IsValid(); }

private:
    ResourceHandle<MeshData> m_mesh;
};

} // namespace ge
