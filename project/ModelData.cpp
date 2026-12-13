#define _USE_MATH_DEFINES
#include "ModelData.h"
#include "GraphicsUtility.h"
#include <fstream>
#include <sstream>
#include <unordered_map>
#include <cassert>
#include <cstring>
#include <cmath>

using namespace Microsoft::WRL;

MeshResource CreateMeshResource(const ComPtr<ID3D12Device> &device, const MeshData &meshData) {
	MeshResource meshResource{};

	meshResource.name = meshData.name;
	meshResource.vertices = meshData.vertices;
	meshResource.materialIndex = meshData.materialIndex;
	meshResource.vertexResource = CreateBufferResource(device, sizeof(VertexData) * meshResource.vertices.size());
	meshResource.vertexBufferView.BufferLocation = meshResource.vertexResource->GetGPUVirtualAddress();
	meshResource.vertexBufferView.SizeInBytes = UINT(sizeof(VertexData) * meshResource.vertices.size());
	meshResource.vertexBufferView.StrideInBytes = sizeof(VertexData);

	VertexData *vertexData = nullptr;
	HRESULT hr = meshResource.vertexResource->Map(0, nullptr, reinterpret_cast<void **>(&vertexData));
	assert(SUCCEEDED(hr));

	// リリースビルドではassertが通らないのでhrの値を使わないため、警告が出ないようにする
	(void)hr;

	std::memcpy(vertexData, meshResource.vertices.data(), sizeof(VertexData) * meshResource.vertices.size());

	return meshResource;
}


std::vector<MaterialData> LoadMaterialTemplateFile(const std::string &directoryPath, const std::string &filename) {
	std::vector<MaterialData> materials;
	MaterialData currentMaterial{};

	bool hasMaterial = false;
	std::string line;

	std::ifstream file(directoryPath + "/" + filename);
	assert(file.is_open());

	while (std::getline(file, line)) {
		std::string identifier;
		std::istringstream s(line);
		s >> identifier;

		if (identifier == "newmtl") {
			if (hasMaterial) {
				materials.push_back(currentMaterial);
				currentMaterial = {};
			}

			s >> currentMaterial.name;
			hasMaterial = true;

		} else if (identifier == "map_Kd") {
			std::string textureFilename;
			s >> textureFilename;

			currentMaterial.textureFilePath = directoryPath + "/" + textureFilename;
		}
	}

	if (hasMaterial) {
		materials.push_back(currentMaterial);
	}

	return materials;
}

ModelData LoadObjFile(const std::string &directoryPath, const std::string &filename) {

	ModelData modelData;            // 構築するModelData
	std::vector<Vector4> positions; // 位置
	std::vector<Vector3> normals;   // 法線
	std::vector<Vector2> texcoords; // テクスチャ座標
	std::unordered_map<std::string, uint32_t> materialIndexMap;

	std::string line;

	std::ifstream file(directoryPath + "/" + filename);
	assert(file.is_open());

	uint32_t currentMaterialIndex = 0;
	std::string currentMeshName = "default";

	MeshData currentMesh{};
	currentMesh.name = currentMeshName;
	currentMesh.materialIndex = currentMaterialIndex;

	auto PushCurrentMesh = [&]() {
		if (!currentMesh.vertices.empty()) {
			modelData.meshes.push_back(currentMesh);

			currentMesh = {};
			currentMesh.name = currentMeshName;
			currentMesh.materialIndex = currentMaterialIndex;
		}
	};

	while (std::getline(file, line)) {
		std::string identifier;
		std::istringstream s(line);
		s >> identifier;

		if (identifier == "mtllib") {
			std::string materialFilename;
			s >> materialFilename;

			modelData.materials = LoadMaterialTemplateFile(directoryPath, materialFilename);

			for (uint32_t materialIndex = 0; materialIndex < modelData.materials.size(); ++materialIndex) {
				materialIndexMap[modelData.materials[materialIndex].name] = materialIndex;
			}

		} else if (identifier == "usemtl") {
			PushCurrentMesh();

			std::string materialName;
			s >> materialName;

			if (materialIndexMap.contains(materialName)) {
				currentMaterialIndex = materialIndexMap[materialName];
			} else {
				currentMaterialIndex = 0;
			}

			currentMesh.name = currentMeshName + "_" + materialName;
			currentMesh.materialIndex = currentMaterialIndex;

		} else if (identifier == "o" || identifier == "g") {
			PushCurrentMesh();

			s >> currentMeshName;

			if (currentMeshName.empty()) {
				currentMeshName = "mesh";
			}

			currentMesh.name = currentMeshName;
			currentMesh.materialIndex = currentMaterialIndex;

		} else if (identifier == "v") {
			Vector4 position;
			s >> position.x >> position.y >> position.z;
			position.w = 1.0f;
			positions.push_back(position);

		} else if (identifier == "vt") {
			Vector2 texcoord;
			s >> texcoord.x >> texcoord.y;
			texcoords.push_back(texcoord);

		} else if (identifier == "vn") {
			Vector3 normal;
			s >> normal.x >> normal.y >> normal.z;
			normals.push_back(normal);

		} else if (identifier == "f") {
			std::vector<VertexData> faceVertices;
			std::string vertexDefinition;

			while (s >> vertexDefinition) {
				std::istringstream v(vertexDefinition);
				uint32_t elementIndices[3] = {};

				for (int32_t element = 0; element < 3; ++element) {
					std::string index;
					std::getline(v, index, '/');

					if (!index.empty()) {
						elementIndices[element] = static_cast<uint32_t>(std::stoi(index));
					}
				}

				assert(elementIndices[0] != 0);
				assert(elementIndices[0] <= positions.size());

				Vector4 position = positions[elementIndices[0] - 1];

				// UVが無いOBJもあるため、無い場合は(0, 0)を入れる
				Vector2 texcoord = {0.0f, 0.0f};

				if (elementIndices[1] != 0) {
					assert(elementIndices[1] <= texcoords.size());

					texcoord = texcoords[elementIndices[1] - 1];
					texcoord.x = 1.0f - texcoord.x;
					texcoord.y = 1.0f - texcoord.y;
				}

				// 法線が無い場合の保険
				Vector3 normal = {0.0f, 0.0f, 1.0f};

				if (elementIndices[2] != 0) {
					assert(elementIndices[2] <= normals.size());

					normal = normals[elementIndices[2] - 1];
					normal.x *= -1.0f;
				}

				position.x *= -1.0f;

				faceVertices.push_back({position, texcoord, normal});
			}

			// 三角形以外の面も三角形に分割して登録する
			for (uint32_t vertexIndex = 1; vertexIndex + 1 < faceVertices.size(); ++vertexIndex) {
				currentMesh.vertices.push_back(faceVertices[0]);
				currentMesh.vertices.push_back(faceVertices[vertexIndex]);
				currentMesh.vertices.push_back(faceVertices[vertexIndex + 1]);
			}
		}
	}

	PushCurrentMesh();

	return modelData;
}


ModelData CreateSphereModelData(uint32_t subdivision, float radius) {
	ModelData modelData{};
	MeshData sphereMesh{};
	sphereMesh.name = "sphere";

	const float kPi = static_cast<float>(M_PI);

	for (uint32_t latitudeIndex = 0; latitudeIndex < subdivision; ++latitudeIndex) {
		float latitude0 = kPi * static_cast<float>(latitudeIndex) / static_cast<float>(subdivision);
		float latitude1 = kPi * static_cast<float>(latitudeIndex + 1) / static_cast<float>(subdivision);

		for (uint32_t longitudeIndex = 0; longitudeIndex < subdivision; ++longitudeIndex) {
			float longitude0 = 2.0f * kPi * static_cast<float>(longitudeIndex) / static_cast<float>(subdivision);
			float longitude1 = 2.0f * kPi * static_cast<float>(longitudeIndex + 1) / static_cast<float>(subdivision);

			Vector3 position0 = {
				radius * std::sin(latitude0) * std::cos(longitude0),
				radius * std::cos(latitude0),
				radius * std::sin(latitude0) * std::sin(longitude0)
			};

			Vector3 position1 = {
				radius * std::sin(latitude1) * std::cos(longitude0),
				radius * std::cos(latitude1),
				radius * std::sin(latitude1) * std::sin(longitude0)
			};

			Vector3 position2 = {
				radius * std::sin(latitude0) * std::cos(longitude1),
				radius * std::cos(latitude0),
				radius * std::sin(latitude0) * std::sin(longitude1)
			};

			Vector3 position3 = {
				radius * std::sin(latitude1) * std::cos(longitude1),
				radius * std::cos(latitude1),
				radius * std::sin(latitude1) * std::sin(longitude1)
			};

			Vector2 texcoord0 = {
				static_cast<float>(longitudeIndex) / static_cast<float>(subdivision),
				static_cast<float>(latitudeIndex) / static_cast<float>(subdivision)
			};


			Vector2 texcoord1 = {
				static_cast<float>(longitudeIndex) / static_cast<float>(subdivision),
				static_cast<float>(latitudeIndex + 1) / static_cast<float>(subdivision)
			};

			Vector2 texcoord2 = {
				static_cast<float>(longitudeIndex + 1) / static_cast<float>(subdivision),
				static_cast<float>(latitudeIndex) / static_cast<float>(subdivision)
			};

			Vector2 texcoord3 = {
				static_cast<float>(longitudeIndex + 1) / static_cast<float>(subdivision),
				static_cast<float>(latitudeIndex + 1) / static_cast<float>(subdivision)
			};

			Vector3 normal0 = Vector3::Normalize(position0);
			Vector3 normal1 = Vector3::Normalize(position1);
			Vector3 normal2 = Vector3::Normalize(position2);
			Vector3 normal3 = Vector3::Normalize(position3);

			// 1枚目の三角形
			sphereMesh.vertices.push_back({{position0.x, position0.y, position0.z, 1.0f}, texcoord0, normal0});
			sphereMesh.vertices.push_back({{position2.x, position2.y, position2.z, 1.0f}, texcoord2, normal2});
			sphereMesh.vertices.push_back({{position1.x, position1.y, position1.z, 1.0f}, texcoord1, normal1});

			// 2枚目の三角形
			sphereMesh.vertices.push_back({{position2.x, position2.y, position2.z, 1.0f}, texcoord2, normal2});
			sphereMesh.vertices.push_back({{position3.x, position3.y, position3.z, 1.0f}, texcoord3, normal3});
			sphereMesh.vertices.push_back({{position1.x, position1.y, position1.z, 1.0f}, texcoord1, normal1});
		}
	}
	modelData.meshes.push_back(sphereMesh);

	return modelData;
}


MeshData CreateWireBoxMeshData() {
	MeshData mesh{};
	mesh.name = "EmitterWireBox";

	// ローカル座標で±1の立方体
	const Vector3 corners[8] = {
		{-1.0f, -1.0f, -1.0f}, {1.0f, -1.0f, -1.0f}, {1.0f, 1.0f, -1.0f}, {-1.0f, 1.0f, -1.0f},
		{-1.0f, -1.0f, 1.0f},  {1.0f, -1.0f, 1.0f},  {1.0f, 1.0f, 1.0f},  {-1.0f, 1.0f, 1.0f}
	};

	// 12本の辺
	const uint32_t edges[12][2] = {{0, 1}, {1, 2}, {2, 3}, {3, 0}, {4, 5}, {5, 6}, {6, 7}, {7, 4}, {0, 4}, {1, 5}, {2, 6}, {3, 7}};

	// 2頂点で1本の線を作る
	for (uint32_t i = 0; i < 12; ++i) {
		for (uint32_t j = 0; j < 2; ++j) {
			const Vector3 &position = corners[edges[i][j]];

			VertexData vertex{};
			vertex.position = {position.x, position.y, position.z, 1.0f};

			vertex.texcoord = {0.0f, 0.0f};
			vertex.normal = {0.0f, 0.0f, 1.0f};

			mesh.vertices.push_back(vertex);
		}
	}

	return mesh;
}