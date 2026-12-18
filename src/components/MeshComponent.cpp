#include "components/MeshComponent.h"

#include "resource/ResourceManager.h"

namespace ge {

MeshComponent::MeshComponent() {
    m_type = ComponentType::Mesh;
    m_className = "MeshComponent";
}

void MeshComponent::OnAttach() {
    if (!meshPath.empty()) SetMesh(meshPath);
}

void MeshComponent::OnDetach() { m_mesh.Reset(); }

void MeshComponent::SetMesh(const std::string& path) {
    meshPath = path;
    if (path.empty()) {
        m_mesh.Reset();
        return;
    }
    m_mesh = ResourceManager::Get().Load<MeshData>(path);
}

} // namespace ge
