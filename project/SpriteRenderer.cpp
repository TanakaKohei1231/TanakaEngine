#include "SpriteRenderer.h"
#include "engine/graphics/DirectXCore.h"
#include "engine/utility/Logger.h"
#include "GraphicsUtility.h"
#include <cassert>

using namespace Microsoft::WRL;

void SpriteRenderer::Initialize(DirectXCore *directXCore, std::ostream &log) {
	assert(directXCore);
	directXCore_ = directXCore;

	// ルートシグネチャの生成
	CreateRootSignature(log);

	// パイプラインステートの生成
	CreateGraphicsPipeline(log);
}

void SpriteRenderer::PreDraw(D3D12_GPU_VIRTUAL_ADDRESS lightAddress) {
	const auto &commandList = directXCore_->GetCommandList();

	// ルートシグネチャを設定
	commandList->SetGraphicsRootSignature(rootSignature_.Get());

	// パイプラインステートを設定
	commandList->SetPipelineState(pipelineState_.Get());

	// 三角形の描画
	commandList->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);

	// 現在の3D用シェーダーで必要な光源CBV
	commandList->SetGraphicsRootConstantBufferView(3, lightAddress);
}

void SpriteRenderer::CreateRootSignature(std::ostream &log) {
	const auto &device = directXCore_->GetDevice();

	D3D12_ROOT_SIGNATURE_DESC descriptionRootSignature{};
	descriptionRootSignature.Flags = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;

	// RootParameter作成。PixelShaderのmaterialとVertexShaderのTransform
	D3D12_ROOT_PARAMETER rootParameters[4] = {};
	rootParameters[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;    // 定数バッファビュー
	rootParameters[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL; // ピクセルシェーダーで見えるようにする
	rootParameters[0].Descriptor.ShaderRegister = 0;                    // b0の0と一致する。もしb11だったら11にする

	rootParameters[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;     // 定数バッファビュー
	rootParameters[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_VERTEX; // 頂点シェーダーで見えるようにする
	rootParameters[1].Descriptor.ShaderRegister = 0;                     // b0の0と一致する。もしb11だったら11にする

	D3D12_DESCRIPTOR_RANGE descriptorRange[1] = {};
	descriptorRange[0].BaseShaderRegister = 0;                                                   // 0から始まる
	descriptorRange[0].NumDescriptors = 1;                                                       // 数は1つ
	descriptorRange[0].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;                              // SRVを使う
	descriptorRange[0].OffsetInDescriptorsFromTableStart = D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND; // Offsetを自動計算

	rootParameters[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;      // DescriptorTableを使う
	rootParameters[2].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;                // PixelShaderで使う
	rootParameters[2].DescriptorTable.pDescriptorRanges = descriptorRange;             // Tableの中身の配列を指定
	rootParameters[2].DescriptorTable.NumDescriptorRanges = _countof(descriptorRange); // Tableで利用する数

	// DirectionalLight用
	rootParameters[3].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
	rootParameters[3].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
	rootParameters[3].Descriptor.ShaderRegister = 1;

	descriptionRootSignature.pParameters = rootParameters;             // RootParameterの配列へのポインタ
	descriptionRootSignature.NumParameters = _countof(rootParameters); // RootParameterの数

	D3D12_STATIC_SAMPLER_DESC staticSamplers[1] = {};
	staticSamplers[0].Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;   // バイリニアフィルタ
	staticSamplers[0].AddressU = D3D12_TEXTURE_ADDRESS_MODE_WRAP; // 0~1の範囲外をリピート
	staticSamplers[0].AddressV = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
	staticSamplers[0].AddressW = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
	staticSamplers[0].ComparisonFunc = D3D12_COMPARISON_FUNC_NEVER;     // 比較しない
	staticSamplers[0].MaxLOD = D3D12_FLOAT32_MAX;                       // ありったけのMipmapを使う
	staticSamplers[0].ShaderRegister = 0;                               // レジスタ番号0を使う
	staticSamplers[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL; // PixelShaderで使う
	descriptionRootSignature.pStaticSamplers = staticSamplers;
	descriptionRootSignature.NumStaticSamplers = _countof(staticSamplers);

	// シリアライズして	バイナリにする
	ComPtr<ID3DBlob> signatureBlob;
	ComPtr<ID3DBlob> errorBlob;

	HRESULT hr = D3D12SerializeRootSignature(&descriptionRootSignature, D3D_ROOT_SIGNATURE_VERSION_1, signatureBlob.GetAddressOf(), errorBlob.GetAddressOf());

	if (FAILED(hr)) {
		Logger::Log(log, reinterpret_cast<char *>(errorBlob->GetBufferPointer()));
		assert(false);
	}

	// バイナリを元に生成
	// メンバ変数にルートシグネチャを生成
	hr = device->CreateRootSignature(0, signatureBlob->GetBufferPointer(), signatureBlob->GetBufferSize(), IID_PPV_ARGS(rootSignature_.GetAddressOf()));

	assert(SUCCEEDED(hr));
	(void)hr;
}


void SpriteRenderer::CreateGraphicsPipeline(std::ostream &log) {
	// DirectX12のデバイスを取得
	const auto &device = directXCore_->GetDevice();

	// DXC関連のオブジェクトを取得
	const auto &dxcUtils = directXCore_->GetDxcUtils();
	const auto &dxcCompiler = directXCore_->GetDxcCompiler();
	const auto &includeHandler = directXCore_->GetIncludeHandler();

	// =========================================================
	// InputLayoutの設定
	// =========================================================

	D3D12_INPUT_ELEMENT_DESC inputElementDescs[3] = {};

	// 頂点座標
	inputElementDescs[0].SemanticName = "POSITION";
	inputElementDescs[0].SemanticIndex = 0;
	inputElementDescs[0].Format = DXGI_FORMAT_R32G32B32A32_FLOAT;
	inputElementDescs[0].AlignedByteOffset = D3D12_APPEND_ALIGNED_ELEMENT;

	// テクスチャ座標
	inputElementDescs[1].SemanticName = "TEXCOORD";
	inputElementDescs[1].SemanticIndex = 0;
	inputElementDescs[1].Format = DXGI_FORMAT_R32G32_FLOAT;
	inputElementDescs[1].AlignedByteOffset = D3D12_APPEND_ALIGNED_ELEMENT;

	// 法線
	inputElementDescs[2].SemanticName = "NORMAL";
	inputElementDescs[2].SemanticIndex = 0;
	inputElementDescs[2].Format = DXGI_FORMAT_R32G32B32_FLOAT;
	inputElementDescs[2].AlignedByteOffset = D3D12_APPEND_ALIGNED_ELEMENT;

	D3D12_INPUT_LAYOUT_DESC inputLayoutDesc{};
	inputLayoutDesc.pInputElementDescs = inputElementDescs;
	inputLayoutDesc.NumElements = _countof(inputElementDescs);

	// =========================================================
	// RasterizerStateの設定
	// =========================================================

	D3D12_RASTERIZER_DESC rasterizerDesc{};
	rasterizerDesc.CullMode = D3D12_CULL_MODE_NONE;
	rasterizerDesc.FillMode = D3D12_FILL_MODE_SOLID;

	// =========================================================
	// シェーダーのコンパイル
	// =========================================================

	ComPtr<IDxcBlob> vertexShaderBlob = CompileShader(L"resources/shaders/Object3D.VS.hlsl", L"vs_6_0", dxcUtils.Get(), dxcCompiler.Get(), includeHandler.Get(), log);

	assert(vertexShaderBlob != nullptr);

	ComPtr<IDxcBlob> pixelShaderBlob = CompileShader( L"resources/shaders/Object3D.PS.hlsl", L"ps_6_0", dxcUtils.Get(), dxcCompiler.Get(), includeHandler.Get(), log);

	assert(pixelShaderBlob != nullptr);

	// =========================================================
	// DepthStencilStateの設定
	// =========================================================

	D3D12_DEPTH_STENCIL_DESC depthStencilDesc{};

	// 現時点では既存のSprite描画と同じ深度設定
	depthStencilDesc.DepthEnable = TRUE;
	depthStencilDesc.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ALL;
	depthStencilDesc.DepthFunc = D3D12_COMPARISON_FUNC_LESS_EQUAL;

	// =========================================================
	// グラフィックスパイプラインの生成
	// =========================================================

	D3D12_GRAPHICS_PIPELINE_STATE_DESC desc{};

	// ルートシグネチャ
	desc.pRootSignature = rootSignature_.Get();

	// 入力レイアウト
	desc.InputLayout = inputLayoutDesc;

	// 頂点シェーダー
	desc.VS = {vertexShaderBlob->GetBufferPointer(), vertexShaderBlob->GetBufferSize()};

	// ピクセルシェーダー
	desc.PS = {pixelShaderBlob->GetBufferPointer(), pixelShaderBlob->GetBufferSize()};

	// 通常ブレンド
	desc.BlendState = CreateBlendDesc(BLEND_MODE_NORMAL);

	// ラスタライザ
	desc.RasterizerState = rasterizerDesc;

	// 深度ステンシル
	desc.DepthStencilState = depthStencilDesc;

	// レンダーターゲット
	desc.NumRenderTargets = 1;
	desc.RTVFormats[0] = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;

	// 深度ステンシルのフォーマット
	desc.DSVFormat = DXGI_FORMAT_D24_UNORM_S8_UINT;

	// 三角形
	desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;

	// マルチサンプリング
	desc.SampleDesc.Count = 1;
	desc.SampleMask = D3D12_DEFAULT_SAMPLE_MASK;

	// パイプラインステートの生成
	HRESULT hr = device->CreateGraphicsPipelineState(&desc, IID_PPV_ARGS(pipelineState_.GetAddressOf()));

	assert(SUCCEEDED(hr));
	(void)hr;
}
