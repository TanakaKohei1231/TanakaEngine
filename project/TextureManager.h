#pragma once
#include <string>
#include <vector>
#include <d3d12.h>
#include <wrl.h>
#include"externals/DirectXTex/DirectXTex.h"

class TextureManager {
  public:
	static TextureManager &GetInstance();

	void Initialize();
	void Finalize();
	void LoadTexture(const std::string &filePath);

  private:
	struct TextureData {
		std::string filePath;
		DirectX::TexMetadata metadata;

		Microsoft::WRL::ComPtr<ID3D12Resource> resource;

		D3D12_CPU_DESCRIPTOR_HANDLE srvHandleCPU{};
		D3D12_GPU_DESCRIPTOR_HANDLE srvHandleGPU{};
	};

	std::vector<TextureData> textureDatas_;
};
