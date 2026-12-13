#pragma once
#include <cstdint>
#include <string>
#include <vector>
#include <d3d12.h>
#include <wrl.h>
#include "engine/math/Vector2.h"
#include "engine/math/Vector3.h"
#include "engine/math/Vector4.h"
#include "engine/math/Matrix4x4.h"

enum LightingType {
	LIGHTING_NONE,
	LIGHTING_LAMBERT,
	LIGHTING_HALF_LAMBERT,
};

struct VertexData {
	Vector4 position;
	Vector2 texcoord;
	Vector3 normal;
};

struct Material {
	Vector4 color;
	int32_t lightingType;
	float padding[3];
	Matrix4x4 uvTransform;
};

struct DirectionalLight {
	Vector4 color;
	Vector3 direction;
	float intensity;
};

struct MaterialData {
	std::string name;
	std::string textureFilePath;
};

struct MeshData {
	std::string name;
	std::vector<VertexData> vertices;
	uint32_t materialIndex = 0;
};

struct ModelData {
	std::vector<MeshData> meshes;
	std::vector<MaterialData> materials;
};

struct ModelMaterialResource {
	std::string name;
	D3D12_GPU_DESCRIPTOR_HANDLE textureSrvHandleGPU{};
};

struct MeshResource {
	std::string name;
	std::vector<VertexData> vertices;
	uint32_t materialIndex = 0;
	Microsoft::WRL::ComPtr<ID3D12Resource> vertexResource;
	D3D12_VERTEX_BUFFER_VIEW vertexBufferView;
};

std::vector<MaterialData> LoadMaterialTemplateFile(const std::string &directoryPath, const std::string &filename);

// OBJファイルの読み込み
ModelData LoadObjFile(const std::string &directoryPath, const std::string &filename);

// メッシュリソースの生成
MeshResource CreateMeshResource(const Microsoft::WRL::ComPtr<ID3D12Device> &device, const MeshData &meshData);

// 球体モデルデータの生成
ModelData CreateSphereModelData(uint32_t subdivision, float radius);

// ワイヤーフレーム用メッシュの生成
MeshData CreateWireBoxMeshData();
