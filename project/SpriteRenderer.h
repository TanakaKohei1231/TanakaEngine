#pragma once
#include <d3d12.h>
#include <iosfwd>
#include <wrl.h>

// 前方宣言
class DirectXCore;

class SpriteRenderer {
  public:
	// 初期化
	void Initialize(DirectXCore *directXCore, std::ostream &log);

	// スプライト共通描画設定
	void PreDraw(D3D12_GPU_VIRTUAL_ADDRESS lightAddress);

	// DirectXCoreの取得
	DirectXCore *GetDirectXCore() const { return directXCore_; }

  private:
	// ルートシグネチャの生成
	void CreateRootSignature(std::ostream &log);

	// グラフィックスパイプラインの生成
	void CreateGraphicsPipeline(std::ostream &log);

	// DirectX12の基盤
	DirectXCore *directXCore_ = nullptr;

	// ルートシグネチャ
	Microsoft::WRL::ComPtr<ID3D12RootSignature> rootSignature_;

	// パイプラインステート
	Microsoft::WRL::ComPtr<ID3D12PipelineState> pipelineState_;
};