#pragma once
#include <cstddef>
#include <d3d12.h>
#include <dxcapi.h>
#include <iosfwd>
#include <string>
#include <wrl.h>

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