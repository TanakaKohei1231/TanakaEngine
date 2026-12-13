#include "TextureManager.h"
#include "GraphicsUtility.h"
#include "engine/graphics/DirectXCore.h"
#include <algorithm>
#include <iterator>
#include <cassert>
#include <stdexcept>
#include <utility>


TextureManager &TextureManager::GetInstance() {
	static TextureManager instance;
	return instance;
}

void TextureManager::Initialize(DirectXCore *directXCore) {
	assert(directXCore);
	directXCore_ = directXCore;

	// 最大テクスチャ枚数分の領域を確保
	textureDatas_.reserve(DirectXCore::kMaxSRVCount - kSRVIndexTop);
}

void TextureManager::Finalize() {
	// テクスチャリソースを解放
	textureDatas_.clear();

	directXCore_ = nullptr;
}

void TextureManager::LoadTexture(const std::string &filePath) {
	assert(directXCore_);

	// 読み込み済みテクスチャを検索
	auto it = std::find_if(textureDatas_.begin(), textureDatas_.end(), [&filePath](const TextureData &textureData) { return textureData.filePath == filePath; });

	// 読み込み済みなら終了
	if (it != textureDatas_.end()) {
		return;
	}

	// テクスチャ枚数の上限チェック
	if (textureDatas_.size() + kSRVIndexTop >= DirectXCore::kMaxSRVCount) {

		throw std::runtime_error("Texture SRV limit exceeded");
	}

	// DirectX関連の取得
	const auto &device = directXCore_->GetDevice();
	const auto &commandList = directXCore_->GetCommandList();
	const auto &srvHeap = directXCore_->GetSrvDescriptorHeap();

	uint32_t descriptorSize = directXCore_->GetDescriptorSizeSRV();

	// テクスチャファイルの読み込み
	DirectX::ScratchImage mipImages = ::LoadTexture(filePath);

	// テクスチャデータの生成
	TextureData textureData{};

	textureData.filePath = filePath;
	textureData.metadata = mipImages.GetMetadata();

	textureData.resource = CreateTextureResource(device, textureData.metadata);

	// SRV番号の計算
	uint32_t srvIndex = static_cast<uint32_t>(textureDatas_.size()) + kSRVIndexTop;

	// ディスクリプタハンドルの取得
	textureData.srvHandleCPU = GetCPUDescriptorHandle(srvHeap, descriptorSize, srvIndex);

	textureData.srvHandleGPU = GetGPUDescriptorHandle(srvHeap, descriptorSize, srvIndex);

	// SRVの設定
	D3D12_SHADER_RESOURCE_VIEW_DESC srvDesc{};

	srvDesc.Format = textureData.metadata.format;
	srvDesc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;

	srvDesc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;

	srvDesc.Texture2D.MipLevels = static_cast<UINT>(textureData.metadata.mipLevels);

	// SRVの生成
	device->CreateShaderResourceView(textureData.resource.Get(), &srvDesc, textureData.srvHandleCPU);

	// テクスチャデータの転送
	textureData.intermediateResource = UploadTextureData(textureData.resource, mipImages, device, commandList);

	// テクスチャ一覧に登録
	textureDatas_.push_back(std::move(textureData));
}


uint32_t TextureManager::GetTextureIndexByFilePath(const std::string &filePath) const {
	// 読み込み済みテクスチャを検索
	auto it = std::find_if(textureDatas_.begin(), textureDatas_.end(), [&filePath](const TextureData &textureData) { return textureData.filePath == filePath; });

	if (it == textureDatas_.end()) {
		throw std::out_of_range("Texture not found: " + filePath);
	}

	return static_cast<uint32_t>(std::distance(textureDatas_.begin(), it));
}

D3D12_GPU_DESCRIPTOR_HANDLE TextureManager::GetSrvHandleGPU(uint32_t textureIndex) const {
	return textureDatas_.at(textureIndex).srvHandleGPU;
}

const DirectX::TexMetadata &TextureManager::GetMetaData(uint32_t textureIndex) const {
	return textureDatas_.at(textureIndex).metadata;
}

void TextureManager::ReleaseIntermediateResources() {
	for (TextureData &textureData : textureDatas_) {
		textureData.intermediateResource.Reset();
	}
}