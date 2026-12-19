#include "TextureManager.h"
#include "GraphicsUtility.h"
#include "engine/graphics/DirectXCore.h"
#include "engine/graphics/SrvManager.h"
#include <cassert>
#include <stdexcept>
#include <utility>

TextureManager &TextureManager::GetInstance() {
	static TextureManager instance;
	return instance;
}

void TextureManager::Initialize(DirectXCore *directXCore, SrvManager *srvManager) {
	assert(directXCore);
	assert(srvManager);

	directXCore_ = directXCore;
	srvManager_ = srvManager;
}

void TextureManager::Finalize() {
	// テクスチャリソースを解放
	textureDatas_.clear();

	directXCore_ = nullptr;
	srvManager_ = nullptr;
}

void TextureManager::LoadTexture(const std::string &filePath) {
	assert(directXCore_);
	assert(srvManager_);

	// 読み込み済みなら終了
	if (textureDatas_.contains(filePath)) {
		return;
	}

	// SRVの上限チェック
	if (!srvManager_->CanAllocate()) {
		throw std::runtime_error("Texture SRV limit exceeded");
	}

	// DirectX関連の取得
	const auto &device = directXCore_->GetDevice();
	const auto &commandList = directXCore_->GetCommandList();

	// テクスチャファイルの読み込み
	DirectX::ScratchImage mipImages = ::LoadTexture(filePath);

	// テクスチャデータの生成
	TextureData textureData{};

	textureData.metadata = mipImages.GetMetadata();

	textureData.resource = CreateTextureResource(device, textureData.metadata);

	// SRVインデックスの確保
	textureData.srvIndex = srvManager_->Allocate();

	// ディスクリプタハンドルの取得
	textureData.srvHandleCPU = srvManager_->GetCPUDescriptorHandle(textureData.srvIndex);

	textureData.srvHandleGPU = srvManager_->GetGPUDescriptorHandle(textureData.srvIndex);

	// SRVの生成
	srvManager_->CreateSRVForTexture2D(textureData.srvIndex, textureData.resource.Get(), textureData.metadata.format, static_cast<UINT>(textureData.metadata.mipLevels));

	// テクスチャデータの転送
	textureData.intermediateResource = UploadTextureData(textureData.resource, mipImages, device, commandList);

	// テクスチャ一覧に登録
	textureDatas_.emplace(filePath, std::move(textureData));
}

uint32_t TextureManager::GetSrvIndex(const std::string &filePath) const { return textureDatas_.at(filePath).srvIndex; }

D3D12_GPU_DESCRIPTOR_HANDLE TextureManager::GetSrvHandleGPU(const std::string &filePath) const {
	return textureDatas_.at(filePath).srvHandleGPU;
}

const DirectX::TexMetadata &TextureManager::GetMetaData(const std::string &filePath) const {
	return textureDatas_.at(filePath).metadata;
}

void TextureManager::ReleaseIntermediateResources() {
	for (auto &textureEntry : textureDatas_) {
		textureEntry.second.intermediateResource.Reset();
	}
}