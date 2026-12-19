#include "SrvManager.h"
#include "DirectXCore.h"
#include "GraphicsUtility.h"
#include <cassert>
#include <stdexcept>

void SrvManager::Initialize(DirectXCore *directXCore) {
	assert(directXCore);

	// DirectXCoreを参照
	directXCore_ = directXCore;

	// SRV用ディスクリプタヒープの生成
	descriptorHeap_ = CreateDescriptorHeap(directXCore_->GetDevice(), D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, kMaxSRVCount, true);

	// ディスクリプタサイズの取得
	descriptorSize_ = directXCore_->GetDevice()->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);

	// 使用インデックスを初期化
	useIndex_ = 0;
}

uint32_t SrvManager::Allocate() {
	// 上限チェック
	if (!CanAllocate()) {
		throw std::runtime_error("SRV limit exceeded");
	}

	// 使用するインデックスを取得
	uint32_t srvIndex = useIndex_;

	// 次のインデックスへ進める
	useIndex_++;

	return srvIndex;
}

bool SrvManager::CanAllocate() const { return useIndex_ < kMaxSRVCount; }

D3D12_CPU_DESCRIPTOR_HANDLE SrvManager::GetCPUDescriptorHandle(uint32_t srvIndex) const {
	return ::GetCPUDescriptorHandle(descriptorHeap_, descriptorSize_, srvIndex);
}

D3D12_GPU_DESCRIPTOR_HANDLE SrvManager::GetGPUDescriptorHandle(uint32_t srvIndex) const {
	return ::GetGPUDescriptorHandle(descriptorHeap_, descriptorSize_, srvIndex);
}

void SrvManager::CreateSRVForTexture2D(uint32_t srvIndex, ID3D12Resource *resource, DXGI_FORMAT format, UINT mipLevels) {
	// SRVの設定
	D3D12_SHADER_RESOURCE_VIEW_DESC srvDesc{};

	srvDesc.Format = format;
	srvDesc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;

	srvDesc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
	srvDesc.Texture2D.MipLevels = mipLevels;

	// SRVの生成
	directXCore_->GetDevice()->CreateShaderResourceView(resource, &srvDesc, GetCPUDescriptorHandle(srvIndex));
}

void SrvManager::CreateSRVForStructuredBuffer(uint32_t srvIndex, ID3D12Resource *resource, UINT numElements, UINT structureByteStride) {
	// SRVの設定
	D3D12_SHADER_RESOURCE_VIEW_DESC srvDesc{};

	srvDesc.Format = DXGI_FORMAT_UNKNOWN;
	srvDesc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;

	srvDesc.ViewDimension = D3D12_SRV_DIMENSION_BUFFER;

	srvDesc.Buffer.FirstElement = 0;
	srvDesc.Buffer.NumElements = numElements;
	srvDesc.Buffer.StructureByteStride = structureByteStride;
	srvDesc.Buffer.Flags = D3D12_BUFFER_SRV_FLAG_NONE;

	// SRVの生成
	directXCore_->GetDevice()->CreateShaderResourceView(resource, &srvDesc, GetCPUDescriptorHandle(srvIndex));
}

void SrvManager::PreDraw() {
	// 描画用ディスクリプタヒープの設定
	ID3D12DescriptorHeap *descriptorHeaps[] = {descriptorHeap_.Get()};

	directXCore_->GetCommandList()->SetDescriptorHeaps(1, descriptorHeaps);
}

void SrvManager::SetGraphicsRootDescriptorTable(UINT rootParameterIndex, uint32_t srvIndex) {
	directXCore_->GetCommandList()->SetGraphicsRootDescriptorTable(rootParameterIndex, GetGPUDescriptorHandle(srvIndex));
}