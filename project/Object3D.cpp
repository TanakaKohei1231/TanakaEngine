#include "Object3D.h"
#include "Model.h"
#include "ModelManager.h"
#include "Object3DRenderer.h"
#include "engine/graphics/DirectXCore.h"
#include <cassert>
#include <stdexcept>

void Object3D::Initialize(Object3DRenderer *renderer) {
	assert(renderer);

	renderer_ = renderer;

	InitializeMaterial();
	InitializeTransformationMatrix();
}

void Object3D::Update(const Matrix4x4 &viewProjectionMatrix) {
	// ワールド行列
	worldMatrix_ = Matrix4x4::MakeAffineMatrix(transform_);

	// 座標変換行列
	wvpData_->world = worldMatrix_;
	wvpData_->WVP = Matrix4x4::Multiply(worldMatrix_, viewProjectionMatrix);

	// マテリアルの更新
	materialData_->color = color_;
	materialData_->lightingType = lightingType_;

	// UV座標変換行列
	Matrix4x4 uvTransformMatrix = Matrix4x4::MakeScaleMatrix(uvTransform_.scale);

	uvTransformMatrix = Matrix4x4::Multiply(uvTransformMatrix, Matrix4x4::MakeRotateZMatrix(uvTransform_.rotate.z));
	uvTransformMatrix = Matrix4x4::Multiply(uvTransformMatrix, Matrix4x4::MakeTranslateMatrix(uvTransform_.translate));

	materialData_->uvTransform = uvTransformMatrix;
}

void Object3D::Draw() {
	// モデル未設定の場合は描画しない
	if (model_ == nullptr) {
		return;
	}

	const auto &commandList = renderer_->GetDirectXCore()->GetCommandList();

	// ブレンドモード
	renderer_->SetBlendMode(blendMode_);

	// マテリアル
	commandList->SetGraphicsRootConstantBufferView(0, materialResource_->GetGPUVirtualAddress());

	// 座標変換行列
	commandList->SetGraphicsRootConstantBufferView(1, wvpResource_->GetGPUVirtualAddress());

	// モデルの描画
	model_->Draw(commandList.Get());
}

void Object3D::InitializeMaterial() {
	const auto &device = renderer_->GetDirectXCore()->GetDevice();

	// マテリアルリソースの生成
	materialResource_ = CreateBufferResource(device, sizeof(Material));

	HRESULT hr = materialResource_->Map(0, nullptr, reinterpret_cast<void **>(&materialData_));

	if (FAILED(hr)) {
		throw std::runtime_error("Material Map failed");
	}

	// マテリアルの初期値
	*materialData_ = {};

	materialData_->color = color_;
	materialData_->lightingType = lightingType_;

	materialData_->uvTransform = Matrix4x4::MakeIdentity4x4();
}

void Object3D::InitializeTransformationMatrix() {
	const auto &device = renderer_->GetDirectXCore()->GetDevice();

	// 座標変換行列リソースの生成
	wvpResource_ = CreateBufferResource(device, sizeof(TransformationMatrix));

	HRESULT hr = wvpResource_->Map(0, nullptr, reinterpret_cast<void **>(&wvpData_));

	if (FAILED(hr)) {
		throw std::runtime_error("TransformationMatrix Map failed");
	}

	// 座標変換行列の初期値
	wvpData_->WVP = Matrix4x4::MakeIdentity4x4();
	wvpData_->world = Matrix4x4::MakeIdentity4x4();
}

void Object3D::SetModel(const std::string &filePath) { model_ = ModelManager::GetInstance().FindModel(filePath); }