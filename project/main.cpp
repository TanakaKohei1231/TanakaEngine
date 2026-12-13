#include <Windows.h>
#include <cstdint>
#include <string>
#include <format>
#include <filesystem>
#include <fstream>
#include <chrono>
#include <d3d12.h>
#include <dxgi1_6.h>
#include <cassert>
#include <dbghelp.h>
#include <strsafe.h>
#include <dxcapi.h>
#include"Matrix4x4.h"
#include"externals/DirectXTex/DirectXTex.h"
#include "externals/DirectXTex/d3dx12.h"
#define _USE_MATH_DEFINES
#include <math.h>
#include <cmath>
#include "Vector2.h"
#include <sstream>
#include <vector>
#include <cstring>
#include <wrl.h>
#include <xaudio2.h>
#define DIRECTINPUT_VERSION 0x0800 // DirectInputのバージョン指定
#include <dinput.h>
#include <Xinput.h>
#include <unordered_map>
#include "engine/camera/DebugCamera.h"
#include "engine/input/Input.h"
#include "engine/platform/Window.h"
#include "engine/utility/Logger.h"
#include "engine/utility/StringUtility.h"
#include "engine/graphics/DirectXCore.h"
#include "engine/debug/DirectXResourceLeakChecker.h"
#include "ParticleSystem.h"
#include "Vector4.h"
#include "ParticleEmitter.h"
#include "GraphicsUtility.h"
#include "SpriteRenderer.h"
#include "Sprite.h"
#include "TextureManager.h"


#pragma comment(lib, "d3d12.lib")
#pragma comment(lib, "dxgi.lib")
#pragma comment(lib, "Dbghelp.lib")
#pragma comment(lib, "dxcompiler.lib")
#pragma comment(lib, "xaudio2.lib")
#pragma comment(lib, "xinput.lib")

#ifdef USE_IMGUI

#include"externals/imgui/imgui.h"
#include"externals/imgui/imgui_impl_dx12.h"
#include"externals/imgui/imgui_impl_win32.h"

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

#endif // USE_IMGUI

using namespace Logger;
using namespace StringUtility;

enum LightingType {
	LIGHTING_NONE,
	LIGHTING_LAMBERT,
	LIGHTING_HALF_LAMBERT,
};

enum ModelType {
	MODEL_PLANE,
	MODEL_SPHERE,
	MODEL_MULTI_MESH,
	MODEL_MULTI_MATERIAL,
	MODEL_COUNT,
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

// チャンクヘッダ
struct ChunkHeader {
	char id[4];   // チャンク毎のID
	int32_t size; // チャンクサイズ
};

// RIFFヘッダチャンク
struct RiffHeader {
	ChunkHeader chunk; // "RIFF"
	char type[4];      // "WAVE"
};

// FMTチャンク
struct FormatChunk {
	ChunkHeader chunk; // "fmt "
	WAVEFORMATEX fmt;  // 波形フォーマット
};

// 音声データ
struct SoundData {
	// 波形フォーマット
	WAVEFORMATEX wfex;
	// バッファの先頭アドレス
	BYTE *pBuffer;
	// バッファのサイズ
	unsigned int bufferSize;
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

struct ModelResource {
	std::string name;
	ModelData modelData;
	std::vector<MeshResource> meshes;
	std::vector<ModelMaterialResource> materials;  // モデルが持つマテリアル一覧
};

struct Object3DInstance {
	int32_t modelIndex;
	Transform transform;

	Transform uvTransform;  // ObjectごとのUVTransform
	Vector4 color;
	int32_t lightingType;
	int32_t blendMode = BLEND_MODE_NORMAL;

	Microsoft::WRL::ComPtr<ID3D12Resource> materialResource;
	Material *materialData;

	Microsoft::WRL::ComPtr<ID3D12Resource> wvpResource;
	TransformationMatrix *wvpData;
};

struct EmitterInstance {
	// Emitter本体
	ParticleEmitter emitter;

	// ワイヤーフレーム用WVP
	Microsoft::WRL::ComPtr<ID3D12Resource> wvpResource;
	TransformationMatrix *wvpData = nullptr;
};

// ログファイル作成関数
std::ofstream CreateLogFile() {
	// ログのディレクトリを用意
	std::filesystem::create_directory("logs");

	// 現在時刻の取得(UTC時刻)
	std::chrono::system_clock::time_point now = std::chrono::system_clock::now();

	// コンマ秒を削る
	std::chrono::time_point<std::chrono::system_clock, std::chrono::seconds> nowSeconds = std::chrono::time_point_cast<std::chrono::seconds>(now);

	// 日本時間に変換
	std::chrono::zoned_time localTime{std::chrono::current_zone(), nowSeconds};

	// formatを使って年月日_時分秒の文字列に変換
	std::string dateString = std::format("{:%Y%m%d_%H%M%S}", localTime);

	// 時刻を使ってファイル名を決定
	std::string logFilePath = std::string("logs/") + dateString + ".log";

	// ファイルを作って書き込み準備
	std::ofstream logStream(logFilePath);

	return logStream;
}

static LONG WINAPI ExportDump(EXCEPTION_POINTERS* exception){
	// 時刻を取得して、時刻を名前に入れたファイルを作成。Dumpsディレクトリ以下に出力
	SYSTEMTIME time;
	GetLocalTime(&time);
	wchar_t filePath[MAX_PATH] = {0};
	CreateDirectory(L"./Dumps", nullptr);
	StringCchPrintfW(filePath, MAX_PATH, L"./Dumps/%04d-%02d%02d-%02d%02d.dmp", time.wYear, time.wMonth, time.wDay, time.wHour, time.wMinute);

	HANDLE dumpFileHandle = CreateFile(filePath, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_WRITE | FILE_SHARE_READ, 0, CREATE_ALWAYS, 0, 0);

	// processIDとクラッシュの発生したthreadIDを取得
	DWORD processId = GetCurrentProcessId();
	DWORD threadId = GetCurrentThreadId();

	// 設定情報を入力
	MINIDUMP_EXCEPTION_INFORMATION minidumpInformation{0};
	minidumpInformation.ThreadId = threadId;
	minidumpInformation.ExceptionPointers = exception;
	minidumpInformation.ClientPointers = TRUE;

	// Dumpの出力。minidumpNormalは必要最低限の情報を出力するフラグ
	MiniDumpWriteDump(GetCurrentProcess(), processId, dumpFileHandle, MiniDumpNormal, &minidumpInformation, nullptr, nullptr);

	// 他に関連付けられているSEH例外ハンドラがあれば実行。通常はプロセスを終了する
	return EXCEPTION_EXECUTE_HANDLER;
}


MeshResource CreateMeshResource(const Microsoft::WRL::ComPtr<ID3D12Device> &device, const MeshData &meshData) {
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

ModelResource CreateModelResource(
	const Microsoft::WRL::ComPtr<ID3D12Device> &device,
	const std::string &name,
	const ModelData &modelData,
	const std::vector<ModelMaterialResource> &materials
) {
	ModelResource modelResource{};

	modelResource.name = name;
	modelResource.modelData = modelData;
	modelResource.materials = materials;

	assert(!modelResource.materials.empty());

	for (const MeshData &meshData : modelData.meshes) {
		modelResource.meshes.push_back(CreateMeshResource(device, meshData));
	}

	return modelResource;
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
				radius * std::sin(latitude0) * std::cos(longitude0), radius * std::cos(latitude0),
				radius * std::sin(latitude0) * std::sin(longitude0)
			};

			Vector3 position1 = {
				radius * std::sin(latitude1) * std::cos(longitude0), radius * std::cos(latitude1),
				radius * std::sin(latitude1) * std::sin(longitude0)
			};

			Vector3 position2 = {
				radius * std::sin(latitude0) * std::cos(longitude1), radius * std::cos(latitude0),
				radius * std::sin(latitude0) * std::sin(longitude1)
			};

			Vector3 position3 = {
				radius * std::sin(latitude1) * std::cos(longitude1), radius * std::cos(latitude1),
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
	const Vector3 corners[8] = {{-1.0f, -1.0f, -1.0f}, {1.0f, -1.0f, -1.0f}, {1.0f, 1.0f, -1.0f}, {-1.0f, 1.0f, -1.0f},

	                            {-1.0f, -1.0f, 1.0f},  {1.0f, -1.0f, 1.0f},  {1.0f, 1.0f, 1.0f},  {-1.0f, 1.0f, 1.0f}};

	// 12本の辺
	const uint32_t edges[12][2] = {{0, 1}, {1, 2}, {2, 3}, {3, 0}, {4, 5}, {5, 6},
	                               {6, 7}, {7, 4}, {0, 4}, {1, 5}, {2, 6}, {3, 7}};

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

SoundData SoundLoadWave(const char *filename) {
	// ファイル入力ストリームのインスタンス
	std::ifstream file;

	// .wavファイルをバイナリモードで開く
	file.open(filename, std::ios_base::binary);

	// ファイルオープン失敗を検出する
	assert(file.is_open());

	// RIFFヘッダーの読み込み
	RiffHeader riff{};
	file.read(reinterpret_cast<char *>(&riff), sizeof(riff));

	// ファイルがRIFFかチェック
	if (strncmp(riff.chunk.id, "RIFF", 4) != 0) {
		assert(0);
	}

	// タイプがWAVEかチェック
	if (strncmp(riff.type, "WAVE", 4) != 0) {
		assert(0);
	}

	// Formatチャンクの読み込み
	FormatChunk format{};

	// チャンクヘッダーの確認
	file.read(reinterpret_cast<char *>(&format.chunk), sizeof(ChunkHeader));
	if (strncmp(format.chunk.id, "fmt ", 4) != 0) {
		assert(0);
	}

	// チャンク本体の読み込み
	assert(format.chunk.size <= sizeof(format.fmt));
	file.read(reinterpret_cast<char *>(&format.fmt), format.chunk.size);

	// Dataチャンクの読み込み
	ChunkHeader data{};
	file.read(reinterpret_cast<char *>(&data), sizeof(data));

	// JUNKチャンクを検出した場合
	if (strncmp(data.id, "JUNK", 4) == 0) {
		// 読み取り位置をJUNKチャンクの終わりまで進める
		file.seekg(data.size, std::ios_base::cur);

		// 再読み込み
		file.read(reinterpret_cast<char *>(&data), sizeof(data));
	}

	if (strncmp(data.id, "data", 4) != 0) {
		assert(0);
	}

	// Dataチャンクのデータ部（波形データ）の読み込み
	char *pBuffer = new char[data.size];
	file.read(pBuffer, data.size);

	// Waveファイルを閉じる
	file.close();

	// returnする為の音声データ
	SoundData soundData = {};

	soundData.wfex = format.fmt;
	soundData.pBuffer = reinterpret_cast<BYTE *>(pBuffer);
	soundData.bufferSize = data.size;

	return soundData;
}


// 音声データ解放
void SoundUnload(SoundData *soundData) {
	// バッファのメモリを解放
	delete[] soundData->pBuffer;

	soundData->pBuffer = 0;
	soundData->bufferSize = 0;
	soundData->wfex = {};
}

// 音声再生
void SoundPlayWave(IXAudio2 *xAudio2, const SoundData &soundData) {
	HRESULT result;

	// 波形フォーマットを元にSourceVoiceの生成
	IXAudio2SourceVoice *pSourceVoice = nullptr;
	result = xAudio2->CreateSourceVoice(&pSourceVoice, &soundData.wfex);
	assert(SUCCEEDED(result));

	// 再生する波形データの設定
	XAUDIO2_BUFFER buf{};
	buf.pAudioData = soundData.pBuffer;
	buf.AudioBytes = soundData.bufferSize;
	buf.Flags = XAUDIO2_END_OF_STREAM;

	// 波形データの再生
	result = pSourceVoice->SubmitSourceBuffer(&buf);
	assert(SUCCEEDED(result));

	result = pSourceVoice->Start();
	assert(SUCCEEDED(result));
}


Object3DInstance CreateObject3DInstance(
	const Microsoft::WRL::ComPtr<ID3D12Device> &device, int32_t modelIndex,
	const Transform &transform
) {

	Object3DInstance object{};

	object.modelIndex = modelIndex;
	object.transform = transform;
	object.color = {1.0f, 1.0f, 1.0f, 1.0f};
	object.lightingType = LIGHTING_HALF_LAMBERT;
	object.uvTransform.scale = {1.0f, 1.0f, 1.0f};
	object.uvTransform.rotate = {0.0f, 0.0f, 0.0f};
	object.uvTransform.translate = {0.0f, 0.0f, 0.0f};

	// マテリアル用リソースを作成
	object.materialResource = CreateBufferResource(device, sizeof(Material));

	HRESULT hr = object.materialResource->Map(0, nullptr, reinterpret_cast<void **>(&object.materialData));
	assert(SUCCEEDED(hr));

	object.materialData->color = object.color;
	object.materialData->lightingType = object.lightingType;
	object.materialData->uvTransform = Matrix4x4::MakeIdentity4x4();

	// WVP用リソースを作成
	object.wvpResource = CreateBufferResource(device, sizeof(TransformationMatrix));

	hr = object.wvpResource->Map(0, nullptr, reinterpret_cast<void **>(&object.wvpData));
	assert(SUCCEEDED(hr));

	object.wvpData->WVP = Matrix4x4::MakeIdentity4x4();
	object.wvpData->world = Matrix4x4::MakeIdentity4x4();

	return object;
}


EmitterInstance CreateEmitterInstance(const Microsoft::WRL::ComPtr<ID3D12Device> &device, const Vector3 &position) {
	EmitterInstance instance{};

	// Emitterの初期化
	instance.emitter.Initialize(position, 3, 0.5f);

	// ワイヤーフレーム用WVPリソース
	instance.wvpResource = CreateBufferResource(device, sizeof(TransformationMatrix));

	// WVPリソースをMap
	HRESULT hr = instance.wvpResource->Map(0, nullptr, reinterpret_cast<void **>(&instance.wvpData));

	assert(SUCCEEDED(hr));
	(void)hr;

	// 初期値
	instance.wvpData->WVP = Matrix4x4::MakeIdentity4x4();

	instance.wvpData->world = Matrix4x4::MakeIdentity4x4();

	return instance;
}



// Windowsアプリでのエントリーポイント(main関数)
int WINAPI WinMain(_In_ HINSTANCE, _In_opt_ HINSTANCE, _In_ LPSTR, _In_ int) {
	CoInitializeEx(0, COINIT_MULTITHREADED);

	DirectXResourceLeakChecker leakCheck;

	// ログファイルの作成
	std::ofstream log = CreateLogFile();

	// 誰も捕捉できなかった場合に捕捉する関数を登録
	SetUnhandledExceptionFilter(ExportDump);

	std::unique_ptr<Window> window = std::make_unique<Window>();
	window->Initialize();

	// DirectXの基礎初期化
	std::unique_ptr<DirectXCore> directXCore = std::make_unique<DirectXCore>();
	directXCore->Initialize(log, window.get());

	// テクスチャマネージャーの初期化
	TextureManager &textureManager = TextureManager::GetInstance();
	textureManager.Initialize(directXCore.get());

	// スプライト共通描画処理の初期化
	SpriteRenderer spriteRenderer;
	spriteRenderer.Initialize(directXCore.get(), log);

	// DirectXCoreが管理するリソースを参照
	const auto &device = directXCore->GetDevice();
	const auto &commandQueue = directXCore->GetCommandQueue();
	const auto &commandAllocator = directXCore->GetCommandAllocator();
	const auto &commandList = directXCore->GetCommandList();

	const auto &srvDescriptorHeap = directXCore->GetSrvDescriptorHeap();

	const uint32_t descriptorSizeSRV = directXCore->GetDescriptorSizeSRV();

	const auto &dxcUtils = directXCore->GetDxcUtils();
	const auto &dxcCompiler = directXCore->GetDxcCompiler();
	const auto &includeHandler = directXCore->GetIncludeHandler();

	// 後続処理で使用するHRESULT
	HRESULT hr = S_OK;

	// RootSignature作成
	D3D12_ROOT_SIGNATURE_DESC descriptionRootSignature{};
	descriptionRootSignature.Flags = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;

	// RootParameter作成。PixelShaderのmaterialとVertexShaderのTransform
	D3D12_ROOT_PARAMETER rootParameters[4] = {};
	rootParameters[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV; // 定数バッファビュー
	rootParameters[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL; // ピクセルシェーダーで見えるようにする
	rootParameters[0].Descriptor.ShaderRegister = 0;                    // b0の0と一致する。もしb11だったら11にする

	rootParameters[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV; // 定数バッファビュー
	rootParameters[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_VERTEX; // 頂点シェーダーで見えるようにする
	rootParameters[1].Descriptor.ShaderRegister = 0;                    // b0の0と一致する。もしb11だったら11にする

	D3D12_DESCRIPTOR_RANGE descriptorRange[1] = {};
	descriptorRange[0].BaseShaderRegister = 0;                                                   // 0から始まる
	descriptorRange[0].NumDescriptors = 1;                                                       // 数は1つ
	descriptorRange[0].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;                              // SRVを使う
	descriptorRange[0].OffsetInDescriptorsFromTableStart = D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND; // Offsetを自動計算

	rootParameters[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;      // DescriptorTableを使う
	rootParameters[2].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;                // PixelShaderで使う
	rootParameters[2].DescriptorTable.pDescriptorRanges = descriptorRange;             // Tableの中身の配列を指定
	rootParameters[2].DescriptorTable.NumDescriptorRanges = _countof(descriptorRange); // Tableで利用する数

	// DirectionalLight用
	rootParameters[3].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
	rootParameters[3].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
	rootParameters[3].Descriptor.ShaderRegister = 1;
	
	descriptionRootSignature.pParameters = rootParameters;              // RootParameterの配列へのポインタ
	descriptionRootSignature.NumParameters = _countof(rootParameters);  // RootParameterの数

	D3D12_STATIC_SAMPLER_DESC staticSamplers[1] = {};
	staticSamplers[0].Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;   // バイリニアフィルタ
	staticSamplers[0].AddressU = D3D12_TEXTURE_ADDRESS_MODE_WRAP; // 0~1の範囲外をリピート
	staticSamplers[0].AddressV = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
	staticSamplers[0].AddressW = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
	staticSamplers[0].ComparisonFunc = D3D12_COMPARISON_FUNC_NEVER;     // 比較しない
	staticSamplers[0].MaxLOD = D3D12_FLOAT32_MAX;                       // ありったけのMipmapを使う
	staticSamplers[0].ShaderRegister = 0;                               // レジスタ番号0を使う
	staticSamplers[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL; // PixelShaderで使う
	descriptionRootSignature.pStaticSamplers = staticSamplers;
	descriptionRootSignature.NumStaticSamplers = _countof(staticSamplers);

	// シリアライズして	バイナリにする
	Microsoft::WRL::ComPtr<ID3DBlob> signatureBlob;
	Microsoft::WRL::ComPtr<ID3DBlob> errorBlob;

	hr = D3D12SerializeRootSignature(
		&descriptionRootSignature,
		D3D_ROOT_SIGNATURE_VERSION_1,
		signatureBlob.GetAddressOf(),
		errorBlob.GetAddressOf()
	);

	if (FAILED(hr)) {
		Log(log, reinterpret_cast<char *>(errorBlob->GetBufferPointer()));
		assert(false);
	}

	// バイナリを元に生成
	Microsoft::WRL::ComPtr<ID3D12RootSignature> rootSignature;
	hr = device->CreateRootSignature(
		0,
		signatureBlob->GetBufferPointer(),
		signatureBlob->GetBufferSize(),
		IID_PPV_ARGS(rootSignature.GetAddressOf())
	);
	assert(SUCCEEDED(hr));

	// InputLayout
	D3D12_INPUT_ELEMENT_DESC inputElementDescs[3] = {};
	inputElementDescs[0].SemanticName = "POSITION";
	inputElementDescs[0].SemanticIndex = 0;
	inputElementDescs[0].Format = DXGI_FORMAT_R32G32B32A32_FLOAT;
	inputElementDescs[0].AlignedByteOffset = D3D12_APPEND_ALIGNED_ELEMENT;
	inputElementDescs[1].SemanticName = "TEXCOORD";
	inputElementDescs[1].SemanticIndex = 0;
	inputElementDescs[1].Format = DXGI_FORMAT_R32G32_FLOAT;
	inputElementDescs[1].AlignedByteOffset = D3D12_APPEND_ALIGNED_ELEMENT;
	inputElementDescs[2].SemanticName = "NORMAL";
	inputElementDescs[2].SemanticIndex = 0;
	inputElementDescs[2].Format = DXGI_FORMAT_R32G32B32_FLOAT;
	inputElementDescs[2].AlignedByteOffset = D3D12_APPEND_ALIGNED_ELEMENT;
	D3D12_INPUT_LAYOUT_DESC inputLayoutDesc{};
	inputLayoutDesc.pInputElementDescs = inputElementDescs;
	inputLayoutDesc.NumElements = _countof(inputElementDescs);

	// BlendStateの設定
	std::vector<D3D12_BLEND_DESC> blendDescs{};
	blendDescs.reserve(BLEND_MODE_COUNT);

	for (int32_t blendMode = 0; blendMode < BLEND_MODE_COUNT; ++blendMode) {
		blendDescs.push_back(CreateBlendDesc(static_cast<BlendMode>(blendMode)));
	}

	// RasterizerStateの設定
	D3D12_RASTERIZER_DESC rasterizerDesc{};
	// 裏面（時計回り）を表示しない
	rasterizerDesc.CullMode = D3D12_CULL_MODE_NONE;
	// 三角形の中を塗りつぶす
	rasterizerDesc.FillMode = D3D12_FILL_MODE_SOLID;

	// Shaderをコンパイルする
	Microsoft::WRL::ComPtr<IDxcBlob> vertexShaderBlob = CompileShader(L"resources/shaders/Object3D.VS.hlsl", L"vs_6_0", dxcUtils.Get(), dxcCompiler.Get(), includeHandler.Get(), log);
	assert(vertexShaderBlob != nullptr);

	Microsoft::WRL::ComPtr<IDxcBlob> pixelShaderBlob = CompileShader(L"resources/shaders/Object3D.PS.hlsl", L"ps_6_0", dxcUtils.Get(), dxcCompiler.Get(), includeHandler.Get(), log);
	assert(pixelShaderBlob != nullptr);

	// DepthStencilStateの設定
	D3D12_DEPTH_STENCIL_DESC depthStencilDesc{};

	// Depthの機能を有効化する
	depthStencilDesc.DepthEnable = true;

	// 書き込み
	depthStencilDesc.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ALL;

	// 比較関数はLessEqual。つまり、近ければ描画される
	depthStencilDesc.DepthFunc = D3D12_COMPARISON_FUNC_LESS_EQUAL;

	// PSOの設定
	std::vector<Microsoft::WRL::ComPtr<ID3D12PipelineState>> graphicsPipelineStates{};
	graphicsPipelineStates.resize(BLEND_MODE_COUNT);

	for (int32_t blendMode = 0; blendMode < BLEND_MODE_COUNT; ++blendMode) {
		D3D12_GRAPHICS_PIPELINE_STATE_DESC graphicsPipelineStateDesc{};
		graphicsPipelineStateDesc.pRootSignature = rootSignature.Get();
		graphicsPipelineStateDesc.InputLayout = inputLayoutDesc;
		graphicsPipelineStateDesc.VS = {vertexShaderBlob->GetBufferPointer(), vertexShaderBlob->GetBufferSize()};
		graphicsPipelineStateDesc.PS = {pixelShaderBlob->GetBufferPointer(), pixelShaderBlob->GetBufferSize()};
		graphicsPipelineStateDesc.BlendState = blendDescs[blendMode];
		graphicsPipelineStateDesc.RasterizerState = rasterizerDesc;
		graphicsPipelineStateDesc.NumRenderTargets = 1;
		graphicsPipelineStateDesc.RTVFormats[0] = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
		graphicsPipelineStateDesc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
		graphicsPipelineStateDesc.SampleDesc.Count = 1;
		graphicsPipelineStateDesc.SampleMask = D3D12_DEFAULT_SAMPLE_MASK;

		// DepthStencilの設定
		graphicsPipelineStateDesc.DepthStencilState = depthStencilDesc;
		graphicsPipelineStateDesc.DSVFormat = DXGI_FORMAT_D24_UNORM_S8_UINT;

		// 実際に生成
		hr = device->CreateGraphicsPipelineState(&graphicsPipelineStateDesc, IID_PPV_ARGS(graphicsPipelineStates[blendMode].GetAddressOf()));
		assert(SUCCEEDED(hr));
	}


	// ===========================================================
	// Emitter範囲表示用のLine PSO
	// ===========================================================

	D3D12_GRAPHICS_PIPELINE_STATE_DESC emitterLinePipelineDesc{};

	emitterLinePipelineDesc.pRootSignature = rootSignature.Get();
	emitterLinePipelineDesc.InputLayout = inputLayoutDesc;

	emitterLinePipelineDesc.VS = {vertexShaderBlob->GetBufferPointer(), vertexShaderBlob->GetBufferSize()};
	emitterLinePipelineDesc.PS = {pixelShaderBlob->GetBufferPointer(), pixelShaderBlob->GetBufferSize()};

	// ブレンドなし
	emitterLinePipelineDesc.BlendState = CreateBlendDesc(BLEND_MODE_NONE);

	// 通常のRasterizer設定を利用
	emitterLinePipelineDesc.RasterizerState = rasterizerDesc;

	// DepthTestは維持し、Depthには書き込まない
	D3D12_DEPTH_STENCIL_DESC emitterLineDepthDesc = depthStencilDesc;
	emitterLineDepthDesc.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ZERO;

	emitterLinePipelineDesc.DepthStencilState = emitterLineDepthDesc;

	// 今回はLINEトポロジーを使用
	emitterLinePipelineDesc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_LINE;

	emitterLinePipelineDesc.NumRenderTargets = 1;
	emitterLinePipelineDesc.RTVFormats[0] = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;

	emitterLinePipelineDesc.DSVFormat = DXGI_FORMAT_D24_UNORM_S8_UINT;

	emitterLinePipelineDesc.SampleDesc.Count = 1;
	emitterLinePipelineDesc.SampleMask = D3D12_DEFAULT_SAMPLE_MASK;

	// PSO生成
	Microsoft::WRL::ComPtr<ID3D12PipelineState> emitterLinePipelineState;

	hr = device->CreateGraphicsPipelineState(&emitterLinePipelineDesc, IID_PPV_ARGS(emitterLinePipelineState.GetAddressOf()));

	assert(SUCCEEDED(hr));
	(void)hr;


	// ===========================================================
	// Particle用RootSignatureの作成
	// ===========================================================

	// Particle用RootSignatureDesc
	D3D12_ROOT_SIGNATURE_DESC particleRootSignatureDesc{};
	particleRootSignatureDesc.Flags = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;

	// Particle用RootParameter
	D3D12_ROOT_PARAMETER particleRootParameters[3] = {};

	// Material用CBV
	particleRootParameters[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
	particleRootParameters[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
	particleRootParameters[0].Descriptor.ShaderRegister = 0;

	// Instancing用SRVのDescriptorRange
	D3D12_DESCRIPTOR_RANGE descriptorRangeForInstancing[1] = {};

	descriptorRangeForInstancing[0].BaseShaderRegister = 0;                      // 0から始まる
	descriptorRangeForInstancing[0].NumDescriptors = 1;                          // 数は1つ
	descriptorRangeForInstancing[0].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV; // SRVを使う
	descriptorRangeForInstancing[0].OffsetInDescriptorsFromTableStart = D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND;

	// Instancing用DescriptorTable
	particleRootParameters[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE; // DescriptorTableを使う
	particleRootParameters[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_VERTEX;          // VertexShaderで使う
	particleRootParameters[1].DescriptorTable.pDescriptorRanges = descriptorRangeForInstancing; // Tableの中身の配列を指定
	particleRootParameters[1].DescriptorTable.NumDescriptorRanges = _countof(descriptorRangeForInstancing); // Tableで利用する数

	// Texture用SRVのDescriptorRange
	D3D12_DESCRIPTOR_RANGE particleTextureDescriptorRange[1] = {};

	particleTextureDescriptorRange[0].BaseShaderRegister = 0;
	particleTextureDescriptorRange[0].NumDescriptors = 1;
	particleTextureDescriptorRange[0].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
	particleTextureDescriptorRange[0].OffsetInDescriptorsFromTableStart = D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND;

	// Texture用DescriptorTable
	particleRootParameters[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
	particleRootParameters[2].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
	particleRootParameters[2].DescriptorTable.pDescriptorRanges = particleTextureDescriptorRange;
	particleRootParameters[2].DescriptorTable.NumDescriptorRanges = _countof(particleTextureDescriptorRange);

	// RootParameterを登録
	particleRootSignatureDesc.pParameters = particleRootParameters;
	particleRootSignatureDesc.NumParameters = _countof(particleRootParameters);

	// Particle専用StaticSampler
	D3D12_STATIC_SAMPLER_DESC particleStaticSamplers[1] = {};

	particleStaticSamplers[0] = staticSamplers[0];

	particleRootSignatureDesc.pStaticSamplers = particleStaticSamplers;
	particleRootSignatureDesc.NumStaticSamplers = _countof(particleStaticSamplers);

	// RootSignatureをシリアライズ
	Microsoft::WRL::ComPtr<ID3DBlob> particleSignatureBlob;
	Microsoft::WRL::ComPtr<ID3DBlob> particleErrorBlob;

	hr = D3D12SerializeRootSignature(&particleRootSignatureDesc, D3D_ROOT_SIGNATURE_VERSION_1, particleSignatureBlob.GetAddressOf(), particleErrorBlob.GetAddressOf());

	if (FAILED(hr)) {
		if (particleErrorBlob != nullptr) {
			Log(log, reinterpret_cast<char *>(particleErrorBlob->GetBufferPointer()));
		}
		assert(false);
	}

	// Particle用RootSignatureを生成
	Microsoft::WRL::ComPtr<ID3D12RootSignature> particleRootSignature;

	hr = device->CreateRootSignature(0, particleSignatureBlob->GetBufferPointer(), particleSignatureBlob->GetBufferSize(), IID_PPV_ARGS(particleRootSignature.GetAddressOf()));

	assert(SUCCEEDED(hr));

	// ===========================================================
	// Particle用GraphicsPipelineStateの作成
	// ===========================================================

	// Particle用InputLayout
	D3D12_INPUT_ELEMENT_DESC particleInputElementDescs[3] = {};

	for (uint32_t index = 0; index < _countof(particleInputElementDescs); ++index) {
		particleInputElementDescs[index] = inputElementDescs[index];
	}

	D3D12_INPUT_LAYOUT_DESC particleInputLayoutDesc{};
	particleInputLayoutDesc.pInputElementDescs = particleInputElementDescs;
	particleInputLayoutDesc.NumElements = _countof(particleInputElementDescs);

	// Particle用BlendState
	D3D12_BLEND_DESC particleBlendDesc = CreateBlendDesc(BLEND_MODE_ADD);

	// Particle用RasterizerState
	D3D12_RASTERIZER_DESC particleRasterizerDesc = rasterizerDesc;

	// Particle用DepthStencilState
	D3D12_DEPTH_STENCIL_DESC particleDepthStencilDesc = depthStencilDesc;

	// ParticleはDepthを書き込まない
	particleDepthStencilDesc.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ZERO;

	// Particle用VertexShaderのコンパイル
	Microsoft::WRL::ComPtr<IDxcBlob> particleVertexShaderBlob = CompileShader(L"resources/shaders/Particle.VS.hlsl", L"vs_6_0", dxcUtils.Get(), dxcCompiler.Get(), includeHandler.Get(), log);

	assert(particleVertexShaderBlob != nullptr);

	// Particle用PixelShaderのコンパイル
	Microsoft::WRL::ComPtr<IDxcBlob> particlePixelShaderBlob = CompileShader(L"resources/shaders/Particle.PS.hlsl", L"ps_6_0", dxcUtils.Get(), dxcCompiler.Get(), includeHandler.Get(), log);

	assert(particlePixelShaderBlob != nullptr);

	// Particle用PSOの設定
	D3D12_GRAPHICS_PIPELINE_STATE_DESC particlePipelineStateDesc{};

	particlePipelineStateDesc.pRootSignature = particleRootSignature.Get();
	particlePipelineStateDesc.InputLayout = particleInputLayoutDesc;
	particlePipelineStateDesc.VS = {particleVertexShaderBlob->GetBufferPointer(), particleVertexShaderBlob->GetBufferSize()};
	particlePipelineStateDesc.PS = {particlePixelShaderBlob->GetBufferPointer(), particlePixelShaderBlob->GetBufferSize()};

	particlePipelineStateDesc.BlendState = particleBlendDesc;
	particlePipelineStateDesc.RasterizerState = particleRasterizerDesc;
	particlePipelineStateDesc.DepthStencilState = particleDepthStencilDesc;

	particlePipelineStateDesc.NumRenderTargets = 1;
	particlePipelineStateDesc.RTVFormats[0] = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
	particlePipelineStateDesc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
	particlePipelineStateDesc.SampleDesc.Count = 1;
	particlePipelineStateDesc.SampleMask = D3D12_DEFAULT_SAMPLE_MASK;
	particlePipelineStateDesc.DSVFormat = DXGI_FORMAT_D24_UNORM_S8_UINT;

	// Particle用PSOを生成
	Microsoft::WRL::ComPtr<ID3D12PipelineState> particlePipelineState;

	hr = device->CreateGraphicsPipelineState(&particlePipelineStateDesc, IID_PPV_ARGS(particlePipelineState.GetAddressOf()));

	assert(SUCCEEDED(hr));

	// マテリアル用のリソースを作る。今回はcolorを1つ分のサイズを用意する
	Microsoft::WRL::ComPtr<ID3D12Resource> materialResource = CreateBufferResource(device, sizeof(Material));

	// マテリアルにデータを書き込む。
	Material *materialData = nullptr;

	// 書き込むためのアドレスを取得
	materialResource->Map(0, nullptr, reinterpret_cast<void **>(&materialData));

	// 今回は赤を書き込んでみる
	materialData->color = {1.0f, 1.0f, 1.0f, 1.0f};

	// 初期ライティング方式はHalf Lambert
	materialData->lightingType = LIGHTING_HALF_LAMBERT;

	materialData->uvTransform = Matrix4x4::MakeIdentity4x4();



	// 平行光源用のリソースを作る
	Microsoft::WRL::ComPtr<ID3D12Resource> directionalLightResource = CreateBufferResource(device, sizeof(DirectionalLight));

	// データを書き込む
	DirectionalLight *directionalLightData = nullptr;

	// 書き込むためのアドレスを取得
	directionalLightResource->Map(0, nullptr, reinterpret_cast<void **>(&directionalLightData));

	// デフォルト値
	directionalLightData->color = {1.0f, 1.0f, 1.0f, 1.0f};
	directionalLightData->direction = {0.0f, -1.0f, 0.0f};
	directionalLightData->intensity = 1.0f;

	// TransformationMatrix用のリソースを作る
	Microsoft::WRL::ComPtr<ID3D12Resource> wvpResource = CreateBufferResource(device, sizeof(TransformationMatrix));

	// データを書き込む
	TransformationMatrix *wvpData = nullptr;

	// 書き込むためのアドレスを取得
	wvpResource->Map(0, nullptr, reinterpret_cast<void **>(&wvpData));

	// 単位行列を書き込んでおく
	wvpData->WVP = Matrix4x4::MakeIdentity4x4();
	wvpData->world = Matrix4x4::MakeIdentity4x4();

	// モデル読み込み
	ModelData modelData = LoadObjFile("resources", "plane.obj");

	// Particle用モデルの作成

	ModelData particleModelData{};
	MeshData particleMeshData{};
	particleMeshData.name = "particle";

	// 左上
	particleMeshData.vertices.push_back({{1.0f, 1.0f, 0.0f, 1.0f}, {0.0f, 0.0f}, {0.0f, 0.0f, 1.0f}});

	// 右上
	particleMeshData.vertices.push_back({{-1.0f, 1.0f, 0.0f, 1.0f}, {1.0f, 0.0f}, {0.0f, 0.0f, 1.0f}});

	// 左下
	particleMeshData.vertices.push_back({{1.0f, -1.0f, 0.0f, 1.0f}, {0.0f, 1.0f}, {0.0f, 0.0f, 1.0f}});

	// 右上
	particleMeshData.vertices.push_back({{-1.0f, 1.0f, 0.0f, 1.0f}, {1.0f, 0.0f}, {0.0f, 0.0f, 1.0f}});

	// 左下
	particleMeshData.vertices.push_back({{1.0f, -1.0f, 0.0f, 1.0f}, {0.0f, 1.0f}, {0.0f, 0.0f, 1.0f}});

	// 右下
	particleMeshData.vertices.push_back({{-1.0f, -1.0f, 0.0f, 1.0f}, {1.0f, 1.0f}, {0.0f, 0.0f, 1.0f}});

	particleModelData.meshes.push_back(particleMeshData);

	// Particle用VertexBufferの作成
	MeshResource particleMeshResource = CreateMeshResource(device, particleMeshData);

	// Emitter範囲表示用のメッシュ
	MeshData emitterWireMeshData = CreateWireBoxMeshData();

	MeshResource emitterWireMeshResource = CreateMeshResource(device, emitterWireMeshData);

	// ===========================================================
	// Instancing用Resourceの作成
	// ===========================================================

	// Instancing用のTransformationMatrixリソースを作る
	Microsoft::WRL::ComPtr<ID3D12Resource> instancingResource = CreateBufferResource(device, sizeof(ParticleForGPU) * ParticleSystem::kNumMaxInstance);

	// 書き込むためのアドレスを取得
	ParticleForGPU *instancingData = nullptr;


	hr = instancingResource->Map(0, nullptr, reinterpret_cast<void **>(&instancingData));

	assert(SUCCEEDED(hr));

	// 単位行列を書き込んでおく
	for (uint32_t index = 0; index < ParticleSystem::kNumMaxInstance; ++index) {
		instancingData[index].WVP = Matrix4x4::MakeIdentity4x4();
		instancingData[index].world = Matrix4x4::MakeIdentity4x4();
		instancingData[index].color = {1.0f, 1.0f, 1.0f, 1.0f};
	}

	ModelData sphereModelData = CreateSphereModelData(16, 1.0f);

	// 配布モデル
	ModelData multiMeshModelData = LoadObjFile("resources", "multiMesh.obj");
	ModelData multiMaterialModelData = LoadObjFile("resources", "multiMaterial.obj");
	ModelData teapotModelData = LoadObjFile("resources", "teapot.obj");
	ModelData bunnyModelData = LoadObjFile("resources", "bunny.obj");
	ModelData suzanneModelData = LoadObjFile("resources", "suzanne.obj");
	ModelData fenceModelData = LoadObjFile("resources", "fence.obj");


	// テクスチャ転送用のコマンドリストを準備
	hr = commandAllocator->Reset();
	assert(SUCCEEDED(hr));

	hr = commandList->Reset(commandAllocator.Get(), nullptr);
	assert(SUCCEEDED(hr));

	// テクスチャの読み込み
	textureManager.LoadTexture("resources/uvChecker.png");
	textureManager.LoadTexture(modelData.materials[0].textureFilePath);
	textureManager.LoadTexture("resources/monsterBall.png");
	textureManager.LoadTexture("resources/checkerBoard.png");
	textureManager.LoadTexture("resources/white1x1.png");
	textureManager.LoadTexture("resources/fence.png");
	textureManager.LoadTexture("resources/circle.png");

	// 転送コマンドの記録を終了
	hr = commandList->Close();
	assert(SUCCEEDED(hr));

	// 転送コマンドの実行
	ID3D12CommandList *commandLists[] = {commandList.Get()};

	commandQueue->ExecuteCommandLists(1, commandLists);

	// GPUの処理完了を待機
	directXCore->WaitForGPU();

	// 中間リソースの解放
	textureManager.ReleaseIntermediateResources();

	// 最初の描画フレームに向けてリセット
	hr = commandAllocator->Reset();
	assert(SUCCEEDED(hr));

	hr = commandList->Reset(commandAllocator.Get(), nullptr);
	assert(SUCCEEDED(hr));

	D3D12_SHADER_RESOURCE_VIEW_DESC instancingSrvDesc{};

	instancingSrvDesc.Format = DXGI_FORMAT_UNKNOWN;

	instancingSrvDesc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;

	instancingSrvDesc.ViewDimension = D3D12_SRV_DIMENSION_BUFFER;

	instancingSrvDesc.Buffer.FirstElement = 0;
	instancingSrvDesc.Buffer.Flags = D3D12_BUFFER_SRV_FLAG_NONE;

	instancingSrvDesc.Buffer.NumElements = ParticleSystem::kNumMaxInstance;

	instancingSrvDesc.Buffer.StructureByteStride = sizeof(ParticleForGPU);

	// SRVの1番を使用
	D3D12_CPU_DESCRIPTOR_HANDLE instancingSrvHandleCPU = GetCPUDescriptorHandle(srvDescriptorHeap, descriptorSizeSRV, 1);

	D3D12_GPU_DESCRIPTOR_HANDLE instancingSrvHandleGPU = GetGPUDescriptorHandle(srvDescriptorHeap, descriptorSizeSRV, 1);

	// SRVの生成
	device->CreateShaderResourceView(instancingResource.Get(), &instancingSrvDesc, instancingSrvHandleCPU);


	auto textureSrvHandleGPU = textureManager.GetSrvHandleGPU(textureManager.GetTextureIndexByFilePath("resources/uvChecker.png"));

	auto textureSrvHandleGPU2 = textureManager.GetSrvHandleGPU(textureManager.GetTextureIndexByFilePath(modelData.materials[0].textureFilePath));

	auto monsterBallTextureSrvHandleGPU = textureManager.GetSrvHandleGPU(textureManager.GetTextureIndexByFilePath("resources/monsterBall.png"));

	auto checkerBoardTextureSrvHandleGPU = textureManager.GetSrvHandleGPU(textureManager.GetTextureIndexByFilePath("resources/checkerBoard.png"));

	auto white1x1TextureSrvHandleGPU = textureManager.GetSrvHandleGPU(textureManager.GetTextureIndexByFilePath("resources/white1x1.png"));

	auto fenceTextureSrvHandleGPU = textureManager.GetSrvHandleGPU(textureManager.GetTextureIndexByFilePath("resources/fence.png"));

	auto circleSrvHandleGPU = textureManager.GetSrvHandleGPU(textureManager.GetTextureIndexByFilePath("resources/circle.png"));

	// 読み込み済みモデル一覧
	std::vector<ModelResource> modelResources;

	ModelMaterialResource uvCheckerMaterial{};
	uvCheckerMaterial.name = "uvChecker";
	uvCheckerMaterial.textureSrvHandleGPU = textureSrvHandleGPU;

	ModelMaterialResource planeMaterial{};
	planeMaterial.name = "planeTexture";
	planeMaterial.textureSrvHandleGPU = textureSrvHandleGPU2;

	ModelMaterialResource monsterBallMaterial{};
	monsterBallMaterial.name = "monsterBall";
	monsterBallMaterial.textureSrvHandleGPU = monsterBallTextureSrvHandleGPU;

	ModelMaterialResource checkerBoardMaterial{};
	checkerBoardMaterial.name = "checkerBoard";
	checkerBoardMaterial.textureSrvHandleGPU = checkerBoardTextureSrvHandleGPU;

	ModelMaterialResource white1x1Material{};
	white1x1Material.name = "white1x1";
	white1x1Material.textureSrvHandleGPU = white1x1TextureSrvHandleGPU;

	ModelMaterialResource fenceMaterial{};
	fenceMaterial.name = "fence";
	fenceMaterial.textureSrvHandleGPU = fenceTextureSrvHandleGPU;


	modelResources.push_back(
		CreateModelResource(
			device,
			"plane",
			modelData,
			std::vector<ModelMaterialResource>{planeMaterial}
		)
	);
	
	modelResources.push_back(
		CreateModelResource(
			device,
			"sphere",
			sphereModelData,
			std::vector<ModelMaterialResource>{uvCheckerMaterial}
		)
	);
	
	modelResources.push_back(
		CreateModelResource(
			device,
			"multiMesh",
			multiMeshModelData,
			std::vector<ModelMaterialResource>{uvCheckerMaterial}
		)
	);
	
	modelResources.push_back(
		CreateModelResource(
			device,
			"multiMaterial",
			multiMaterialModelData,
			std::vector<ModelMaterialResource>{uvCheckerMaterial, monsterBallMaterial}
		)
	);

	modelResources.push_back(
		CreateModelResource(
			device,
			"teapot",
			teapotModelData,
			std::vector<ModelMaterialResource>{checkerBoardMaterial}
		)
	);
	
	modelResources.push_back(
		CreateModelResource(
			device,
			"bunny",
			bunnyModelData,
			std::vector<ModelMaterialResource>{uvCheckerMaterial}
		)
	);
	
	modelResources.push_back(
		CreateModelResource(
			device,
			"suzanne",
			suzanneModelData,
			std::vector<ModelMaterialResource>{white1x1Material}
		)
	);

	modelResources.push_back(
		CreateModelResource(
			device,
			"fence",
			fenceModelData,
			std::vector<ModelMaterialResource>{fenceMaterial}
		)
	);


	ParticleDrawContext particleDrawContext{};

	particleDrawContext.commandList = commandList.Get();
	particleDrawContext.rootSignature = particleRootSignature.Get();
	particleDrawContext.pipelineState = particlePipelineState.Get();
	particleDrawContext.vertexBufferView = particleMeshResource.vertexBufferView;
	particleDrawContext.materialBufferAddress = materialResource->GetGPUVirtualAddress();
	particleDrawContext.instancingSrvHandleGPU = instancingSrvHandleGPU;
	particleDrawContext.textureSrvHandleGPU = circleSrvHandleGPU;
	particleDrawContext.vertexCount = static_cast<uint32_t>(particleMeshResource.vertices.size());



	// ===========================================================
	// XAudio2の初期化
	// ===========================================================

	// XAudio2エンジンのインスタンスを生成
	Microsoft::WRL::ComPtr<IXAudio2> xAudio2;
	hr = XAudio2Create(xAudio2.GetAddressOf(), 0, XAUDIO2_DEFAULT_PROCESSOR);
	assert(SUCCEEDED(hr));

	// マスターボイスを生成
	IXAudio2MasteringVoice *masterVoice = nullptr;
	hr = xAudio2->CreateMasteringVoice(&masterVoice);
	assert(SUCCEEDED(hr));

	// 音声読み込み
	SoundData soundData1 = SoundLoadWave("resources/Alarm01.wav");

	// 音声再生
	SoundPlayWave(xAudio2.Get(), soundData1);



	// Inputの初期化
	Input::GetInstance()->Initialize(window.get());


	// ===========================================================
	// ゲーム用変数の宣言
	// ===========================================================


	Transform transform = {};
	transform.scale = {1.0f, 1.0f, 1.0f};

	Sprite sprite;
	sprite.Initialize(&spriteRenderer, "resources/uvChecker.png");

	sprite.SetPosition({0.0f, 0.0f});
	sprite.SetSize({256.0f, 256.0f});
	sprite.SetRotation(0.0f);
	sprite.SetColor({1.0f, 1.0f, 1.0f, 1.0f});

	#ifdef USE_IMGUI

	Transform uvTransformSprite{};
	uvTransformSprite.scale = {1.0f, 1.0f, 1.0f};
	uvTransformSprite.rotate = {0.0f, 0.0f, 0.0f};
	uvTransformSprite.translate = {0.0f, 0.0f, 0.0f};

	#endif

	// Particleの初期化
	ParticleSystem particleSystem{};
	particleSystem.Initialize();

	// Emitter一覧
	std::vector<EmitterInstance> emitterInstances;

	// 最初のEmitterを1個生成
	emitterInstances.push_back(CreateEmitterInstance(device, {0.0f, 0.0f, 0.0f}));

	std::vector<std::unique_ptr<Sprite>> sprites;

	for (uint32_t i = 0; i < 5; ++i) {
		auto sprite = std::make_unique<Sprite>();

		if (i % 2 == 0) {
			sprite->Initialize(&spriteRenderer, "resources/uvChecker.png");
		} else {
			sprite->Initialize(&spriteRenderer, "resources/monsterBall.png");
		}

		sprite->SetPosition({100.0f + 150.0f * static_cast<float>(i), 100.0f});

		sprite->SetSize({100.0f, 100.0f});

		sprites.push_back(std::move(sprite));
	}


	#ifdef USE_IMGUI

	// Particleの一時停止フラグ
	bool isParticlePause = false;

	// ビルボードの有効化
	bool useBillboard = true;

	#endif // USE_IMGUI


	// デバッグ表示用のMaterial Resource
	Microsoft::WRL::ComPtr<ID3D12Resource> emitterWireMaterialResource = CreateBufferResource(device, sizeof(Material));

	Material *emitterWireMaterialData = nullptr;

	hr = emitterWireMaterialResource->Map(0, nullptr, reinterpret_cast<void **>(&emitterWireMaterialData));

	assert(SUCCEEDED(hr));

	// ワイヤーフレームの色
	emitterWireMaterialData->color = {1.0f, 0.7f, 0.1f, 1.0f};

	// ライティングなし
	emitterWireMaterialData->lightingType = LIGHTING_NONE;

	// UV変換なし
	emitterWireMaterialData->uvTransform = Matrix4x4::MakeIdentity4x4();

	// Emitterの範囲表示
	bool showEmitterBounds = true;


	// ライティング方式
	int lightingType = LIGHTING_HALF_LAMBERT;

	const char *lightingTypeItems[] = {
		"None",
		"Lambert",
		"Half Lambert",
	};

	std::unique_ptr<DebugCamera> debugCamera = std::make_unique<DebugCamera>();

	#ifdef USE_IMGUI

	// ImGuiで選択中のモデル
	int32_t selectedModelIndex = 0;

	#endif

	// 生成済みオブジェクト一覧
	std::vector<Object3DInstance> objectInstances;

	// ImGuiで設定するパーティクルの更新速度
	float imguiDeltaTime = 1.0f / 60.0f;

	// パーティクルの更新速度
	float deltaTime = imguiDeltaTime;

	// ===========================================================
	// メインループ
	// ===========================================================

	while (true) {

		// windowsのメッセージ処理
		// falseならゲームループを抜ける
		if (!window->ProcessMessage()) {
			break;
		}


		// 入力更新
		Input::GetInstance()->Update();


		// ===========================================================
		// ImGuiの準備
		// ===========================================================

		#ifdef USE_IMGUI

		ImGui_ImplDX12_NewFrame();
		ImGui_ImplWin32_NewFrame();
		ImGui::NewFrame();

		#endif // USE_IMGUI

		// ===========================================================
		// ここからゲームの処理
		// ===========================================================


		//
		// 更新処理
		//

		// 数字の0キーが押されていたら出力ウィンドウに「Press 0」と表示
		if (Input::GetInstance()->IsPressKey(DIK_0)) {
			OutputDebugStringA("Press 0\n");
		}

		// 数字の0キーを押した瞬間なら出力ウィンドウに「Trigger 0」と表示
		if (Input::GetInstance()->IsTriggerKey(DIK_0)) {
			OutputDebugStringA("Trigger 0\n");
		}

		// 数字の0キーを離した瞬間なら出力ウィンドウに「Release 0」と表示
		if (Input::GetInstance()->IsReleaseTriggerKey(DIK_0)) {
			OutputDebugStringA("Release 0\n");
		}

		// Spaceキーを押した瞬間なら音声を再生
		if (Input::GetInstance()->IsTriggerKey(DIK_SPACE)) {
			SoundPlayWave(xAudio2.Get(), soundData1);
		}

		// GamePadのAボタンを押した瞬間なら音声を再生
		if (Input::GetInstance()->IsTriggerGamePadButton(XINPUT_GAMEPAD_A)) {
			SoundPlayWave(xAudio2.Get(), soundData1);
		}

		#ifdef USE_IMGUI


		ImGui::Begin("Texture Color");
		// サウンドのキー説明
		ImGui::Text("Press SPACE key : Play Sound");

		// ゲームパッドのキー説明
		ImGui::SeparatorText("GamePad");
		ImGui::Text("GamePad : %s", Input::GetInstance()->IsGamePadConnected() ? "Connected" : "Not Connected");
		ImGui::Text("Left Stick : Pivot Rotate Camera");
		ImGui::Text("LT / RT : Move Camera Z");
		ImGui::Text("D-Pad : Move Camera XY");


		if (ImGui::TreeNode("Sprite")) {
			Vector2 position = sprite.GetPosition();
			Vector2 size = sprite.GetSize();
			float rotation = sprite.GetRotation();
			Vector4 color = sprite.GetColor();
			Vector2 anchorPoint = sprite.GetAnchorPoint();
			Vector2 textureLeftTop = sprite.GetTextureLeftTop();
			Vector2 textureSize = sprite.GetTextureSize();
			bool isFlipX = sprite.GetFlipX();
			bool isFlipY = sprite.GetFlipY();

			ImGui::DragFloat2("Position", &position.x, 1.0f);
			ImGui::DragFloat2("Size", &size.x, 1.0f);
			ImGui::SliderAngle("Rotation", &rotation);
			ImGui::ColorEdit4("Color", &color.x);
			ImGui::SliderFloat2("Anchor Point", &anchorPoint.x, 0.0f, 1.0f);
			ImGui::DragFloat2("Texture Left Top", &textureLeftTop.x, 1.0f);
			ImGui::DragFloat2("Texture Size", &textureSize.x, 1.0f);
			ImGui::Checkbox("Flip X", &isFlipX);
			ImGui::Checkbox("Flip Y", &isFlipY);


			sprite.SetPosition(position);
			sprite.SetSize(size);
			sprite.SetRotation(rotation);
			sprite.SetColor(color);
			sprite.SetAnchorPoint(anchorPoint);
			sprite.SetFlipX(isFlipX);
			sprite.SetFlipY(isFlipY);
			sprite.SetTextureLeftTop(textureLeftTop);
			sprite.SetTextureSize(textureSize);

			if (ImGui::TreeNode("UVTransform")) {
				ImGui::DragFloat2("UV Translate", &uvTransformSprite.translate.x, 0.01f);
				ImGui::DragFloat2("UV Scale", &uvTransformSprite.scale.x, 0.01f);
				ImGui::SliderAngle("UV Rotate", &uvTransformSprite.rotate.z);

				sprite.SetUVTransform(Matrix4x4::MakeAffineMatrix(uvTransformSprite));

				ImGui::TreePop();
			}

			ImGui::TreePop();
		}


		// パーティクル周りの設定
		ImGui::SeparatorText("Particle");

		// 初期化
		if (ImGui::Button("ParticleInitialize")) {
			particleSystem.Initialize();
		}

		// 一時停止
		ImGui::Checkbox("Particle Pause", &isParticlePause);

		// パーティクルの実行速度
		ImGui::DragFloat("Particle Execution speed", &imguiDeltaTime, 0.001f, 0.0f, 1.0f / 60.0f);

		if (isParticlePause) {
			deltaTime = 0.0f;
		} else {
			deltaTime = imguiDeltaTime;
		}

		// ビルボードの有効化
		ImGui::Checkbox("Use Billboard", &useBillboard);
		particleSystem.SetBillboardEnabled(useBillboard);


		ImGui::SeparatorText("Emitter Create");

		// Emitterを追加
		if (ImGui::Button("Create Emitter")) {
			Vector3 position{static_cast<float>(emitterInstances.size()) * 2.0f, 0.0f, 0.0f};

			emitterInstances.push_back(CreateEmitterInstance(device, position));
		}

		ImGui::Checkbox("Show Emitter Bounds", &showEmitterBounds);

		ImGui::SeparatorText("Emitter List");

		for (int32_t emitterIndex = 0; emitterIndex < static_cast<int32_t>(emitterInstances.size()); ++emitterIndex) {

			EmitterInstance &instance = emitterInstances[emitterIndex];
			ParticleEmitter &emitter = instance.emitter;

			ImGui::PushID(emitterIndex);

			bool shouldDelete = false;

			std::string label = std::format("Emitter {}", emitterIndex);

			if (ImGui::TreeNode(label.c_str())) {

				// 即時発生
				if (ImGui::Button("Add Particle")) {
					emitter.Emit(particleSystem);
				}

				// 有効・無効
				bool enabled = emitter.IsEnabled();

				if (ImGui::Checkbox("Enable Emitter", &enabled)) {
					emitter.SetEnabled(enabled);
				}

				// 位置
				Vector3 position = emitter.GetTransform().translate;

				if (ImGui::DragFloat3("Position", &position.x, 0.05f)) {
					emitter.SetPosition(position);
				}

				// 発生数
				int count = static_cast<int>(emitter.GetCount());

				if (ImGui::SliderInt("Emit Count", &count, 0, 100)) {
					emitter.SetCount(static_cast<uint32_t>(count));
				}

				// 発生頻度
				float frequency = emitter.GetFrequency();

				if (ImGui::DragFloat("Emit Frequency", &frequency, 0.01f, 0.0f, 10.0f)) {
					emitter.SetFrequency(frequency);
				}

				// 発生設定
				ParticleSpawnSettings &settings = emitter.GetSpawnSettings();

				ImGui::SeparatorText("Spawn Settings");

				// 発生位置のランダム幅
				ImGui::DragFloat3("Position Range", &settings.positionRange.x, 0.05f, 0.0f, 100.0f);

				// 初速度
				ImGui::DragFloat3("Base Velocity", &settings.baseVelocity.x, 0.05f, -100.0f, 100.0f);

				// 速度のランダム幅
				ImGui::DragFloat3("Velocity Range", &settings.velocityRange.x, 0.05f, 0.0f, 100.0f);

				// 基準色
				ImGui::ColorEdit4("Base Color", &settings.baseColor.x);

				// 色のランダム幅
				ImGui::DragFloat3("Color Range", &settings.colorRange.x, 0.01f, 0.0f, 1.0f);

				// 寿命
				ImGui::DragFloat("Min Lifetime", &settings.minLifetime, 0.05f, 0.01f, 30.0f);

				// 最大寿命
				ImGui::DragFloat("Max Lifetime", &settings.maxLifetime, 0.05f, 0.01f, 30.0f);

				// 最小寿命が最大寿命を超えないようにする
				if (settings.minLifetime > settings.maxLifetime) {
					settings.maxLifetime = settings.minLifetime;
				}

				// エミッターの削除
				if (ImGui::Button("Delete Emitter")) {
					shouldDelete = true;
				}

				ImGui::TreePop();
			}

			ImGui::PopID();

			if (shouldDelete) {
				// GPUがリソースを使い終わってから破棄する
				directXCore->WaitForGPU();

				emitterInstances.erase(emitterInstances.begin() + emitterIndex);

				break;
			}
		}


		ImGui::SeparatorText("Model Create");

		std::vector<const char *> modelNames;

		for (ModelResource &modelResource : modelResources) {
			modelNames.push_back(modelResource.name.c_str());
		}

		if (selectedModelIndex < 0 || selectedModelIndex >= static_cast<int32_t>(modelResources.size())) {
			selectedModelIndex = 0;
		}

		ImGui::Combo("Create Model", &selectedModelIndex, modelNames.data(), static_cast<int32_t>(modelNames.size()));

		if (ImGui::Button("Create")) {
			Transform newObjectTransform{};
			newObjectTransform.scale = {1.0f, 1.0f, 1.0f};
			newObjectTransform.rotate = {0.0f, 0.0f, 0.0f};

			// 生成するたびに少し横へずらす
			newObjectTransform.translate = {static_cast<float>(objectInstances.size()) * 1.5f, 0.0f, 0.0f};

			objectInstances.push_back(CreateObject3DInstance(device, selectedModelIndex, newObjectTransform));
		}

		ImGui::SeparatorText("Object List");

		for (int32_t objectIndex = 0; objectIndex < static_cast<int32_t>(objectInstances.size()); ++objectIndex) {
			Object3DInstance &object = objectInstances[objectIndex];
			ModelResource &model = modelResources[object.modelIndex];

			ImGui::PushID(objectIndex);

			std::string treeLabel = std::format("Object {} : {}", objectIndex, model.name);

			bool shouldDelete = false;

			if (ImGui::TreeNode(treeLabel.c_str())) {
				ImGui::ColorEdit4("Color", &object.color.x);
				ImGui::Combo("Lighting Type", &object.lightingType, lightingTypeItems, _countof(lightingTypeItems));

				const char *blendModeItems[] = {"None", "Normal", "Add", "Subtract", "Multiply", "Screen",};

				ImGui::Combo("Blend Mode", &object.blendMode, blendModeItems, _countof(blendModeItems));

				ImGui::DragFloat3("Translate", &object.transform.translate.x, 0.01f);
				ImGui::DragFloat3("Rotate", &object.transform.rotate.x, 0.01f);
				ImGui::DragFloat3("Scale", &object.transform.scale.x, 0.01f);

				if (ImGui::TreeNode("UVTransform")) {
					ImGui::DragFloat2("UV Translate", &object.uvTransform.translate.x, 0.01f, -10.0f, 10.0f);
					ImGui::DragFloat2("UV Scale", &object.uvTransform.scale.x, 0.01f, -10.0f, 10.0f);
					ImGui::SliderAngle("UV Rotate", &object.uvTransform.rotate.z);

					ImGui::TreePop();
				}

				if (ImGui::Button("Delete")) {
					shouldDelete = true;
				}

				ImGui::TreePop();
			}

			ImGui::PopID();

			if (shouldDelete) {
				objectInstances.erase(objectInstances.begin() + objectIndex);
				break;
			}
		}

		ImGui::Combo("Lighting Type", &lightingType, lightingTypeItems, _countof(lightingTypeItems));

		ImGui::ColorEdit4("Light Color", &directionalLightData->color.x);
		ImGui::DragFloat3("Light Direction", &directionalLightData->direction.x, 0.01f);
		ImGui::DragFloat("Light Intensity", &directionalLightData->intensity, 0.01f);

		ImGui::End();

		#endif // USE_IMGUI

		// ライティングタイプの適用
		materialData->lightingType = lightingType;


		debugCamera->Update();

		for (Object3DInstance &object : objectInstances) {
			Matrix4x4 worldMatrix = Matrix4x4::MakeAffineMatrix(object.transform);
			Matrix4x4 worldViewProjectionMatrix = Matrix4x4::Multiply(worldMatrix, debugCamera->GetViewProjectionMatrix());

			object.wvpData->WVP = worldViewProjectionMatrix;
			object.wvpData->world = worldMatrix;

			object.materialData->color = object.color;
			object.materialData->lightingType = object.lightingType;

			Matrix4x4 objectUvTransformMatrix = Matrix4x4::MakeScaleMatrix(object.uvTransform.scale);
			objectUvTransformMatrix = Matrix4x4::Multiply(objectUvTransformMatrix, Matrix4x4::MakeRotateZMatrix(object.uvTransform.rotate.z));
			objectUvTransformMatrix = Matrix4x4::Multiply(objectUvTransformMatrix, Matrix4x4::MakeTranslateMatrix(object.uvTransform.translate));

			object.materialData->uvTransform = objectUvTransformMatrix;
		}

		// すべてのEmitterを更新
		for (EmitterInstance &instance : emitterInstances) {
			instance.emitter.Update(deltaTime, particleSystem);
		}

		// カメラの回転行列を取得
		const Matrix4x4 &cameraMatrix = debugCamera->GetCameraRotationMatrix();

		// パーティクルの更新
		particleSystem.Update(deltaTime, debugCamera->GetViewProjectionMatrix(), cameraMatrix, instancingData);

		// すべてのEmitterのワイヤーフレームを更新
		for (EmitterInstance &instance : emitterInstances) {

			// Emitterの生成設定
			const ParticleSpawnSettings &settings = instance.emitter.GetSpawnSettings();

			// EmitterのTransform
			const Transform &emitterTransform = instance.emitter.GetTransform();

			// ワイヤーフレームのTransform
			Transform wireTransform{};

			// 生成範囲をScaleに反映
			wireTransform.scale = settings.positionRange;

			// 現在はAABBなので回転なし
			wireTransform.rotate = {0.0f, 0.0f, 0.0f};

			// Emitterの位置を中心にする
			wireTransform.translate = emitterTransform.translate;

			// World行列
			Matrix4x4 worldMatrix = Matrix4x4::MakeAffineMatrix(wireTransform);

			// WVP行列
			Matrix4x4 wvpMatrix = Matrix4x4::Multiply(worldMatrix, debugCamera->GetViewProjectionMatrix());

			// EmitterごとのGPUリソースへ書き込む
			instance.wvpData->world = worldMatrix;
			instance.wvpData->WVP = wvpMatrix;
		}


		// スプライトの更新
		sprite.Update();

		for (const auto &spriteInstance : sprites) {
			spriteInstance->Update();
		}

		// Lightの方向は正規化しておく
		directionalLightData->direction = Vector3::Normalize(directionalLightData->direction);


		#ifdef USE_IMGUI

		// ImGuiの内部コマンドを生成する
		ImGui::Render();

		#endif // USE_IMGUI


		//
		// 更新処理終了
		//



		// ===========================================================
		// ここまでゲームの処理
		// ===========================================================


		// 描画前処理
		directXCore->PreDraw();

		// RootSignatureを設定。PSOに設定しているけど別途設定が必要
		commandList->SetGraphicsRootSignature(rootSignature.Get());

		// 形状を設定。PSOに設定しているものとはまた別。同じものを設定すると考えておけば良い
		commandList->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);

		for (Object3DInstance &object : objectInstances) {
			ModelResource &model = modelResources[object.modelIndex];

			assert(0 <= object.blendMode);
			assert(object.blendMode < BLEND_MODE_COUNT);

			// BlendModeごとにPSOを切り替える
			commandList->SetPipelineState(graphicsPipelineStates[object.blendMode].Get());

			// モデル用Materialを設定
			commandList->SetGraphicsRootConstantBufferView(0, object.materialResource->GetGPUVirtualAddress());

			// モデル用WVPを設定
			commandList->SetGraphicsRootConstantBufferView(1, object.wvpResource->GetGPUVirtualAddress());

			// DirectionalLightを設定
			commandList->SetGraphicsRootConstantBufferView(3, directionalLightResource->GetGPUVirtualAddress());

			for (MeshResource &mesh : model.meshes) {
				assert(mesh.materialIndex < model.materials.size());

				ModelMaterialResource &material = model.materials[mesh.materialIndex];

				commandList->IASetVertexBuffers(0, 1, &mesh.vertexBufferView);

				// Meshごとにマテリアル、今回はテクスチャを切り替える
				commandList->SetGraphicsRootDescriptorTable(2, material.textureSrvHandleGPU);

				// 描画
				commandList->DrawInstanced(UINT(mesh.vertices.size()), 1, 0, 0);
			}
		}


		// Particleの描画処理
		particleSystem.Draw(particleDrawContext);


		// ===========================================================
		// Emitterの範囲をワイヤーフレームで描画
		// ===========================================================

		if (showEmitterBounds && !emitterInstances.empty()) {

			// 全Emitterで共通の描画設定
			commandList->SetGraphicsRootSignature(rootSignature.Get());

			commandList->SetPipelineState(emitterLinePipelineState.Get());

			commandList->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_LINELIST);

			commandList->IASetVertexBuffers(0, 1, &emitterWireMeshResource.vertexBufferView);

			commandList->SetGraphicsRootConstantBufferView(0, emitterWireMaterialResource->GetGPUVirtualAddress());

			commandList->SetGraphicsRootDescriptorTable(2, white1x1TextureSrvHandleGPU);

			commandList->SetGraphicsRootConstantBufferView(3, directionalLightResource->GetGPUVirtualAddress());

			// Emitterごとに異なるWVPで描画
			for (const EmitterInstance &instance : emitterInstances) {

				commandList->SetGraphicsRootConstantBufferView(1, instance.wvpResource->GetGPUVirtualAddress());

				commandList->DrawInstanced(static_cast<UINT>(emitterWireMeshResource.vertices.size()), 1, 0, 0);
			}
		}


		// スプライト共通描画設定
		spriteRenderer.PreDraw(directionalLightResource->GetGPUVirtualAddress());

		// スプライトの描画
		sprite.Draw();

		for (const auto &sprite : sprites) {
			sprite->Draw();
		}


		#ifdef USE_IMGUI

		// 実際のcommandListのImGuiの描画コマンドを積む
		ImGui_ImplDX12_RenderDrawData(ImGui::GetDrawData(), commandList.Get());

		#endif // USE_IMGUI


		// 描画後処理
		directXCore->PostDraw();
	}

	#ifdef USE_IMGUI

	// ImGuiの終了処理
	ImGui_ImplDX12_Shutdown();
	ImGui_ImplWin32_Shutdown();
	ImGui::DestroyContext();

	#endif // USE_IMGUI

	// XAudio2解放
	xAudio2.Reset();

	// 音声データ解放
	SoundUnload(&soundData1);

	// スプライトの解放
	sprites.clear();

	// テクスチャマネージャーの終了
	textureManager.Finalize();

	Log(log, ConvertString(std::format(L"\nlog\n")));

	window->Finalize();

	CoUninitialize();

	return 0;
}