#pragma once
#include <cstdint>
#include <d3d12.h>
#include <wrl.h>
#include "externals/DirectXTex/DirectXTex.h"
#include "engine/math/Matrix4x4.h"
#include "engine/math/Vector2.h"
#include "engine/math/Vector3.h"
#include "engine/math/Vector4.h"

// 前方宣言
class SpriteRenderer;

class Sprite {
  public:
	// 初期化
	void Initialize(SpriteRenderer *spriteRenderer, D3D12_GPU_DESCRIPTOR_HANDLE textureHandle);

	// 更新
	void Update();

	// 描画
	void Draw();

	Vector2 GetPosition() const { return position_; }
	float GetRotation() const { return rotation_; }
	Vector2 GetSize() const { return size_; }
	Vector4 GetColor() const;


	void SetPosition(const Vector2 &position) { position_ = position; }
	void SetRotation(float rotation) { rotation_ = rotation; }
	void SetSize(const Vector2 &size) { size_ = size; }
	void SetColor(const Vector4 &color);


  private:
	// 頂点データ
	struct VertexData {
		Vector4 position;
		Vector2 texcoord;
		Vector3 normal;
	};

	// マテリアルデータ
	struct Material {
		Vector4 color;
		int32_t lightingType;
		float padding[3];
		Matrix4x4 uvTransform;
	};

	// リソースの初期化
	void InitializeVertexBuffer();
	void InitializeIndexBuffer();
	void InitializeMaterial();
	void InitializeTransformationMatrix();

	// スプライト共通描画処理
	SpriteRenderer *spriteRenderer_ = nullptr;

	// 頂点・インデックス
	Microsoft::WRL::ComPtr<ID3D12Resource> vertexResource_;
	Microsoft::WRL::ComPtr<ID3D12Resource> indexResource_;

	D3D12_VERTEX_BUFFER_VIEW vertexBufferView_{};
	D3D12_INDEX_BUFFER_VIEW indexBufferView_{};

	VertexData *vertexData_ = nullptr;
	uint32_t *indexData_ = nullptr;

	// マテリアル
	Microsoft::WRL::ComPtr<ID3D12Resource> materialResource_;
	Material *materialData_ = nullptr;

	// 座標変換行列
	Microsoft::WRL::ComPtr<ID3D12Resource> transformationMatrixResource_;
	TransformationMatrix *transformationMatrixData_ = nullptr;

	// テクスチャのGPUディスクリプタハンドル
	D3D12_GPU_DESCRIPTOR_HANDLE textureHandle_{};

	// 座標・回転・サイズ
	Vector2 position_ = {0.0f, 0.0f};
	float rotation_ = 0.0f;
	Vector2 size_ = {640.0f, 360.0f};

	// アンカー位置（0.0～1.0）
	Vector2 anchorPoint_ = {0.0f, 0.0f};

	DirectX::XMFLOAT2 textureLeftTop_ = {0.0f, 0.0f};
	DirectX::XMFLOAT2 textureSize_ = {100.0f, 100.0f};
};