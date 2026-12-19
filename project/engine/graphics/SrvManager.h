#pragma once
#include <cstdint>
#include <d3d12.h>
#include <wrl.h>

// 前方宣言
class DirectXCore;

// SRV管理クラス
class SrvManager {
  public:
	// 初期化
	void Initialize(DirectXCore *directXCore);

	// SRVインデックスの確保
	uint32_t Allocate();

	// SRVを確保できるか
	bool CanAllocate() const;

	// ディスクリプタハンドルの取得
	D3D12_CPU_DESCRIPTOR_HANDLE GetCPUDescriptorHandle(uint32_t srvIndex) const;
	D3D12_GPU_DESCRIPTOR_HANDLE GetGPUDescriptorHandle(uint32_t srvIndex) const;

	// テクスチャ用SRVの生成
	void CreateSRVForTexture2D(uint32_t srvIndex, ID3D12Resource *resource, DXGI_FORMAT format, UINT mipLevels);

	// StructuredBuffer用SRVの生成
	void CreateSRVForStructuredBuffer(uint32_t srvIndex, ID3D12Resource *resource, UINT numElements, UINT structureByteStride);

	// 描画前処理
	void PreDraw();

	// SRVのセット
	void SetGraphicsRootDescriptorTable(UINT rootParameterIndex, uint32_t srvIndex);

	// ディスクリプタヒープの取得
	const Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> &GetDescriptorHeap() const { return descriptorHeap_; }

	// SRVの最大数
	static constexpr uint32_t kMaxSRVCount = 512;

	SrvManager() = default;
	~SrvManager() = default;

	// コピー禁止
	SrvManager(const SrvManager &) = delete;
	SrvManager &operator=(const SrvManager &) = delete;

  private:
	// DirectX共通処理
	DirectXCore *directXCore_ = nullptr;

	// ディスクリプタヒープ
	Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> descriptorHeap_;

	// ディスクリプタサイズ
	uint32_t descriptorSize_ = 0;

	// 次に使用するSRVインデックス
	uint32_t useIndex_ = 0;
};