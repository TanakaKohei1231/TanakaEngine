#pragma once
#include "externals/DirectXTex/DirectXTex.h"
#include <cstdint>
#include <d3d12.h>
#include <string>
#include <unordered_map>
#include <wrl.h>

// 前方宣言
class DirectXCore;
class SrvManager;

class TextureManager {
  public:
	static TextureManager &GetInstance();

	void Initialize(DirectXCore *directXCore, SrvManager *srvManager);

	void Finalize();

	// テクスチャの読み込み
	void LoadTexture(const std::string &filePath);

	// 転送用中間リソースの解放
	void ReleaseIntermediateResources();

	// SRVインデックスの取得
	uint32_t GetSrvIndex(const std::string &filePath) const;

	// GPUディスクリプタハンドルの取得
	D3D12_GPU_DESCRIPTOR_HANDLE GetSrvHandleGPU(const std::string &filePath) const;

	// メタデータの取得
	const DirectX::TexMetadata &GetMetaData(const std::string &filePath) const;

  private:
	// テクスチャデータ
	struct TextureData {
		DirectX::TexMetadata metadata{};

		Microsoft::WRL::ComPtr<ID3D12Resource> resource;
		Microsoft::WRL::ComPtr<ID3D12Resource> intermediateResource;

		uint32_t srvIndex = 0;

		D3D12_CPU_DESCRIPTOR_HANDLE srvHandleCPU{};
		D3D12_GPU_DESCRIPTOR_HANDLE srvHandleGPU{};
	};

	DirectXCore *directXCore_ = nullptr;
	SrvManager *srvManager_ = nullptr;

	// テクスチャ一覧
	std::unordered_map<std::string, TextureData> textureDatas_;

	// シングルトンにする
	TextureManager() = default;
	~TextureManager() = default;
	TextureManager(const TextureManager &) = delete;
	TextureManager &operator=(const TextureManager &) = delete;
};