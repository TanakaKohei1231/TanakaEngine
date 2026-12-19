#pragma once
#include <cstddef>
#include <d3d12.h>
#include <dxcapi.h>
#include <iosfwd>
#include <string>
#include <wrl.h>
#include <cstdint>
#include "externals/DirectXTex/DirectXTex.h"

// ブレンドモード
enum BlendMode {
	BLEND_MODE_NONE,
	BLEND_MODE_NORMAL,
	BLEND_MODE_ADD,
	BLEND_MODE_SUBTRACT,
	BLEND_MODE_MULTIPLY,
	BLEND_MODE_SCREEN,

	BLEND_MODE_COUNT,
};

// シェーダーのコンパイル
Microsoft::WRL::ComPtr<IDxcBlob> CompileShader(
	const std::wstring &filePath,
	const wchar_t *profile,
	IDxcUtils *dxcUtils,
	IDxcCompiler3 *dxcCompiler,
	IDxcIncludeHandler *includeHandler,
	std::ostream &log
);

// バッファリソースの生成
Microsoft::WRL::ComPtr<ID3D12Resource> CreateBufferResource(const Microsoft::WRL::ComPtr<ID3D12Device> &device, size_t sizeInBytes);

// ブレンド設定の生成
D3D12_BLEND_DESC CreateBlendDesc(BlendMode blendMode);

// テクスチャファイルの読み込み
DirectX::ScratchImage LoadTexture(const std::string &filePath);

// テクスチャリソースの生成
Microsoft::WRL::ComPtr<ID3D12Resource> CreateTextureResource(
	const Microsoft::WRL::ComPtr<ID3D12Device> &device,
	const DirectX::TexMetadata &metadata
);

// テクスチャデータの転送
[[nodiscard]]
Microsoft::WRL::ComPtr<ID3D12Resource> UploadTextureData(
	const Microsoft::WRL::ComPtr<ID3D12Resource> &texture,
	const DirectX::ScratchImage &mipImages,
	const Microsoft::WRL::ComPtr<ID3D12Device> &device,
	const Microsoft::WRL::ComPtr<ID3D12GraphicsCommandList> &commandList
);

// ディスクリプタハンドルの取得
D3D12_CPU_DESCRIPTOR_HANDLE GetCPUDescriptorHandle(
	const Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> &descriptorHeap,
	uint32_t descriptorSize, uint32_t index
);

D3D12_GPU_DESCRIPTOR_HANDLE GetGPUDescriptorHandle(
	const Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> &descriptorHeap,
	uint32_t descriptorSize,
	uint32_t index
);

// ディスクリプタヒープの生成
Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> CreateDescriptorHeap(const Microsoft::WRL::ComPtr<ID3D12Device> &device, D3D12_DESCRIPTOR_HEAP_TYPE heapType, UINT numDescriptors, bool shaderVisible);

// 深度ステンシル用テクスチャリソースの生成
Microsoft::WRL::ComPtr<ID3D12Resource>
CreateDepthStencilTextureResource(const Microsoft::WRL::ComPtr<ID3D12Device> &device, int32_t width, int32_t height);