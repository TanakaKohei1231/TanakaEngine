#pragma once
#include "GraphicsUtility.h"
#include <d3d12.h>
#include <iosfwd>
#include <vector>
#include <wrl.h>

class DirectXCore;

class Object3DRenderer {
  public:
	// 初期化
	void Initialize(DirectXCore *directXCore, std::ostream &log);

	// 共通描画設定
	void PreDraw(D3D12_GPU_VIRTUAL_ADDRESS lightAddress);

	// ブレンドモードの変更
	void SetBlendMode(int32_t blendMode);

	// ワイヤーフレーム用共通描画設定
	void PreDrawWireframe(D3D12_GPU_VIRTUAL_ADDRESS lightAddress);

	// DirectXCoreの取得
	DirectXCore *GetDirectXCore() const { return directXCore_; }

  private:
	// ルートシグネチャの生成
	void CreateRootSignature(std::ostream &log);

	// グラフィックスパイプラインの生成
	void CreateGraphicsPipeline(std::ostream &log);

	// DirectX基盤
	DirectXCore *directXCore_ = nullptr;

	// ルートシグネチャ
	Microsoft::WRL::ComPtr<ID3D12RootSignature> rootSignature_;

	// ブレンドモードごとのPSO
	std::vector<Microsoft::WRL::ComPtr<ID3D12PipelineState>> graphicsPipelineStates_;

	// ワイヤーフレーム用PSO
	Microsoft::WRL::ComPtr<ID3D12PipelineState> emitterLinePipelineState_;
};
