#pragma once
#include "GraphicsUtility.h"
#include "ModelData.h"

class Object3DRenderer;
class Model;

class Object3D {
  public:
	Object3D() = default;
	~Object3D() = default;

	void Initialize(Object3DRenderer *renderer);
	void Update(const Matrix4x4 &viewProjectionMatrix);
	void Draw();

	// モデルの変更
	void SetModel(const Model *model) { model_ = model; }

	void SetModel(const std::string &filePath);

	const Model *GetModel() const { return model_; }

	// Transformの設定
	void SetScale(const Vector3 &scale) { transform_.scale = scale; }
	void SetRotate(const Vector3 &rotate) { transform_.rotate = rotate; }
	void SetTranslate(const Vector3 &translate) { transform_.translate = translate; }

	// Transformの取得
	Transform &GetTransform() { return transform_; }
	Transform &GetUVTransform() { return uvTransform_; }

	// マテリアル情報の取得
	Vector4 &GetColor() { return color_; }
	int32_t &GetLightingType() { return lightingType_; }
	int32_t &GetBlendMode() { return blendMode_; }

	// ワールド行列の取得
	const Matrix4x4 &GetWorldMatrix() const { return worldMatrix_; }

  private:
	// リソースの初期化
	void InitializeMaterial();
	void InitializeTransformationMatrix();

	// 共通描画部
	Object3DRenderer *renderer_ = nullptr;

	// モデル
	const Model *model_ = nullptr;

	// 座標変換
	Transform transform_ = {{1.0f, 1.0f, 1.0f}, {0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}};

	Matrix4x4 worldMatrix_ = Matrix4x4::MakeIdentity4x4();

	// UV座標変換
	Transform uvTransform_ = {{1.0f, 1.0f, 1.0f}, {0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}};

	// マテリアル設定
	Vector4 color_ = {1.0f, 1.0f, 1.0f, 1.0f};

	int32_t lightingType_ = LIGHTING_HALF_LAMBERT;
	int32_t blendMode_ = BLEND_MODE_NORMAL;

	// マテリアルリソース
	Microsoft::WRL::ComPtr<ID3D12Resource> materialResource_;
	Material *materialData_ = nullptr;

	// 座標変換行列リソース
	Microsoft::WRL::ComPtr<ID3D12Resource> wvpResource_;
	TransformationMatrix *wvpData_ = nullptr;



	Object3D(const Object3D &) = delete;
	Object3D &operator=(const Object3D &) = delete;
};