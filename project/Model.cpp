#include "Model.h"
#include "TextureManager.h"
#include "engine/graphics/DirectXCore.h"
#include <cassert>
#include <stdexcept>

void Model::Initialize(DirectXCore *directXCore, const std::string &name, const ModelData &modelData, const std::vector<std::string> &texturePaths) {
	assert(directXCore);

	name_ = name;

	const auto &device = directXCore->GetDevice();

	TextureManager &textureManager = TextureManager::GetInstance();

	materials_.resize(modelData.materials.size());

	// メッシュごとのリソースの生成
	for (const MeshData &meshData : modelData.meshes) {

		if (meshData.vertices.empty()) {
			continue;
		}

		uint32_t materialIndex = meshData.materialIndex;

		// マテリアルを持たないモデルへの対応
		if (materialIndex >= materials_.size()) {
			materials_.resize(materialIndex + 1);
		}

		ModelMaterialResource &material = materials_[materialIndex];

		// 未設定のマテリアルの読み込み
		if (material.textureSrvHandleGPU.ptr == 0) {

			std::string texturePath;

			// 指定されたテクスチャを優先
			if (materialIndex < texturePaths.size() && !texturePaths[materialIndex].empty()) {
				texturePath = texturePaths[materialIndex];
			} else if (materialIndex < modelData.materials.size()) {
				texturePath = modelData.materials[materialIndex].textureFilePath;
			}

			// テクスチャが存在しないマテリアル
			if (texturePath.empty()) {
				texturePath = "resources/white1x1.png";
			}

			textureManager.LoadTexture(texturePath);

			uint32_t textureIndex = textureManager.GetTextureIndexByFilePath(texturePath);

			material.name = texturePath;

			material.textureSrvHandleGPU = textureManager.GetSrvHandleGPU(textureIndex);
		}

		meshes_.push_back(CreateMeshResource(device, meshData));
	}

	if (meshes_.empty()) {
		throw std::runtime_error("Model has no meshes: " + name);
	}
}

void Model::Draw(ID3D12GraphicsCommandList *commandList) const {
	for (const MeshResource &mesh : meshes_) {

		const ModelMaterialResource &material = materials_.at(mesh.materialIndex);

		// 頂点バッファ
		commandList->IASetVertexBuffers(0, 1, &mesh.vertexBufferView);

		// メッシュごとのテクスチャ
		commandList->SetGraphicsRootDescriptorTable(2, material.textureSrvHandleGPU);

		// 描画
		commandList->DrawInstanced(static_cast<UINT>(mesh.vertices.size()), 1, 0, 0);
	}
}