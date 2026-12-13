#include "Sprite.h"
#include "SpriteRenderer.h"
#include "engine/platform/Window.h"
#include "engine/graphics/DirectXCore.h"
#include "GraphicsUtility.h"
#include "TextureManager.h"
#include <cassert>

void Sprite::Initialize(SpriteRenderer *spriteRenderer, const std::string &textureFilePath) {
	assert(spriteRenderer);
	spriteRenderer_ = spriteRenderer;

	// テクスチャ番号の取得
	SetTexture(textureFilePath);

	// 頂点バッファの初期化
	InitializeVertexBuffer();

	// インデックスバッファの初期化
	InitializeIndexBuffer();

	// マテリアルの初期化
	InitializeMaterial();

	// 座標変換行列の初期化
	InitializeTransformationMatrix();

	// スプライトのサイズを画像のサイズに合わせる
	size_ = textureSize_;

	// 頂点・座標変換情報を更新
	Update();
}

void Sprite::Update() {
	// アンカーポイントを考慮した頂点座標
	float left = 0.0f - anchorPoint_.x;
	float right = 1.0f - anchorPoint_.x;
	float top = 0.0f - anchorPoint_.y;
	float bottom = 1.0f - anchorPoint_.y;

	// 左右反転
	if (isFlipX_) {
		left = -left;
		right = -right;
	}

	// 上下反転
	if (isFlipY_) {
		top = -top;
		bottom = -bottom;
	}


	// テクスチャ情報を取得
	const DirectX::TexMetadata &metadata = TextureManager::GetInstance().GetMetaData(textureIndex_);

	// テクスチャ全体のサイズ
	float textureWidth = static_cast<float>(metadata.width);
	float textureHeight = static_cast<float>(metadata.height);

	// 切り出し範囲をUV座標に変換
	float texLeft = textureLeftTop_.x / textureWidth;

	float texRight = (textureLeftTop_.x + textureSize_.x) / textureWidth;

	float texTop = textureLeftTop_.y / textureHeight;

	float texBottom = (textureLeftTop_.y + textureSize_.y) / textureHeight;


	// 左下
	vertexData_[0].position = {left, bottom, 0.0f, 1.0f};
	vertexData_[0].texcoord = {texLeft, texBottom};
	vertexData_[0].normal = {0.0f, 0.0f, -1.0f};

	// 左上
	vertexData_[1].position = {left, top, 0.0f, 1.0f};
	vertexData_[1].texcoord = {texLeft, texTop};
	vertexData_[1].normal = {0.0f, 0.0f, -1.0f};

	// 右下
	vertexData_[2].position = {right, bottom, 0.0f, 1.0f};
	vertexData_[2].texcoord = {texRight, texBottom};
	vertexData_[2].normal = {0.0f, 0.0f, -1.0f};

	// 右上
	vertexData_[3].position = {right, top, 0.0f, 1.0f};
	vertexData_[3].texcoord = {texRight, texTop};
	vertexData_[3].normal = {0.0f, 0.0f, -1.0f};

	// 座標・回転・サイズを変換情報へ反映
	Transform transform{};

	transform.scale = {size_.x, size_.y, 1.0f};
	transform.rotate = {0.0f, 0.0f, rotation_};
	transform.translate = {position_.x, position_.y, 0.0f};

	// ワールド行列
	Matrix4x4 worldMatrix = Matrix4x4::MakeAffineMatrix(transform);

	// 平行投影行列
	Matrix4x4 projectionMatrix = Matrix4x4::MakeOrthographicMatrix(0.0f, 0.0f, float(Window::kClientWidth), float(Window::kClientHeight), 0.0f, 100.0f);

	// WVP行列
	transformationMatrixData_->WVP = Matrix4x4::Multiply(worldMatrix, projectionMatrix);

	// World行列
	transformationMatrixData_->world = worldMatrix;
}

void Sprite::Draw() {
	const auto &commandList = spriteRenderer_->GetDirectXCore()->GetCommandList();

	// 頂点バッファを設定
	commandList->IASetVertexBuffers(0, 1, &vertexBufferView_);

	// インデックスバッファを設定
	commandList->IASetIndexBuffer(&indexBufferView_);

	// マテリアルを設定
	commandList->SetGraphicsRootConstantBufferView(0, materialResource_->GetGPUVirtualAddress());

	// 座標変換行列を設定
	commandList->SetGraphicsRootConstantBufferView(1, transformationMatrixResource_->GetGPUVirtualAddress());

	// テクスチャを設定
	commandList->SetGraphicsRootDescriptorTable(2, TextureManager::GetInstance().GetSrvHandleGPU(textureIndex_));

	// 描画
	commandList->DrawIndexedInstanced(6, 1, 0, 0, 0);
}

void Sprite::InitializeVertexBuffer() {
	const auto &device = spriteRenderer_->GetDirectXCore()->GetDevice();

	vertexResource_ = CreateBufferResource(device, sizeof(VertexData) * 4);

	// 頂点バッファビュー
	vertexBufferView_.BufferLocation = vertexResource_->GetGPUVirtualAddress();

	vertexBufferView_.SizeInBytes = sizeof(VertexData) * 4;

	vertexBufferView_.StrideInBytes = sizeof(VertexData);

	// 頂点データを書き込むためのアドレス
	HRESULT hr = vertexResource_->Map(0, nullptr, reinterpret_cast<void **>(&vertexData_));

	assert(SUCCEEDED(hr));
	(void)hr;
}


void Sprite::InitializeIndexBuffer() {
	const auto &device = spriteRenderer_->GetDirectXCore()->GetDevice();

	// インデックスリソースの生成
	indexResource_ = CreateBufferResource(device, sizeof(uint32_t) * 6);

	// インデックスバッファビューの設定
	indexBufferView_.BufferLocation = indexResource_->GetGPUVirtualAddress();

	indexBufferView_.SizeInBytes = sizeof(uint32_t) * 6;
	indexBufferView_.Format = DXGI_FORMAT_R32_UINT;

	// インデックスデータのアドレスを取得
	HRESULT hr = indexResource_->Map(0, nullptr, reinterpret_cast<void **>(&indexData_));

	assert(SUCCEEDED(hr));
	(void)hr;

	// インデックスの初期値
	indexData_[0] = 0;
	indexData_[1] = 1;
	indexData_[2] = 2;
	indexData_[3] = 1;
	indexData_[4] = 3;
	indexData_[5] = 2;
}



void Sprite::InitializeMaterial() {
	const auto &device = spriteRenderer_->GetDirectXCore()->GetDevice();

	// マテリアルリソースの生成
	materialResource_ = CreateBufferResource(device, sizeof(Material));

	// マテリアルデータのアドレスを取得
	HRESULT hr = materialResource_->Map(0, nullptr, reinterpret_cast<void **>(&materialData_));

	assert(SUCCEEDED(hr));
	(void)hr;

	// マテリアルの初期値
	*materialData_ = {};

	materialData_->color = {1.0f, 1.0f, 1.0f, 1.0f};

	// LIGHTING_NONEに相当
	materialData_->lightingType = 0;

	materialData_->uvTransform = Matrix4x4::MakeIdentity4x4();
}



void Sprite::InitializeTransformationMatrix() {
	const auto &device = spriteRenderer_->GetDirectXCore()->GetDevice();

	// 座標変換行列リソースの生成
	transformationMatrixResource_ = CreateBufferResource(device, sizeof(TransformationMatrix));

	// データを書き込むアドレスを取得
	HRESULT hr = transformationMatrixResource_->Map(0, nullptr, reinterpret_cast<void **>(&transformationMatrixData_));

	assert(SUCCEEDED(hr));
	(void)hr;

	// 初期値
	transformationMatrixData_->WVP = Matrix4x4::MakeIdentity4x4();

	transformationMatrixData_->world = Matrix4x4::MakeIdentity4x4();
}

void Sprite::AdjustTextureSize() {
	// テクスチャ情報を取得
	const DirectX::TexMetadata &metadata = TextureManager::GetInstance().GetMetaData(textureIndex_);

	// 切り出し範囲を画像全体にする
	textureLeftTop_ = {0.0f, 0.0f};

	textureSize_ = {static_cast<float>(metadata.width), static_cast<float>(metadata.height)};
}

Vector4 Sprite::GetColor() const {
	assert(materialData_ != nullptr);
	return materialData_->color;
}

void Sprite::SetColor(const Vector4 &color) {
	assert(materialData_ != nullptr);
	materialData_->color = color;
}

void Sprite::SetTexture(const std::string &textureFilePath) {
	// テクスチャ番号の取得
	textureIndex_ = TextureManager::GetInstance().GetTextureIndexByFilePath(textureFilePath);

	// 切り出し範囲を初期化
	AdjustTextureSize();
}