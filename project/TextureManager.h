#pragma once
#include <string>
#include <vector>
#include <cstdint>
#include <d3d12.h>
#include <wrl.h>
#include "externals/DirectXTex/DirectXTex.h"

// 前方宣言
class DirectXCore;

class TextureManager {
  public:
	static TextureManager &GetInstance();

	void Initialize(DirectXCore *directXCore);
	void Finalize();

	// テクスチャの読み込み
	void LoadTexture(const std::string &filePath);

	// 転送用中間リソースの解放
	void ReleaseIntermediateResources();

	// テクスチャ番号の取得
	uint32_t GetTextureIndexByFilePath(const std::string &filePath) const;

	// GPUディスクリプタハンドルの取得
	D3D12_GPU_DESCRIPTOR_HANDLE GetSrvHandleGPU(uint32_t textureIndex) const;

	// メタデータの取得
	const DirectX::TexMetadata &GetMetaData(uint32_t textureIndex) const;

  private:

	// SRVの開始番号
	static constexpr uint32_t kSRVIndexTop = 2;

	 // テクスチャデータ
	struct TextureData {
		std::string filePath;
		DirectX::TexMetadata metadata{};

		Microsoft::WRL::ComPtr<ID3D12Resource> resource;

		Microsoft::WRL::ComPtr<ID3D12Resource> intermediateResource;

		D3D12_CPU_DESCRIPTOR_HANDLE srvHandleCPU{};
		D3D12_GPU_DESCRIPTOR_HANDLE srvHandleGPU{};
	};


	DirectXCore *directXCore_ = nullptr;

	// テクスチャ一覧
	std::vector<TextureData> textureDatas_;

	// シングルトンにする
	TextureManager() = default;
	~TextureManager() = default;
	TextureManager(const TextureManager &) = delete;
	TextureManager &operator=(const TextureManager &) = delete;
};
