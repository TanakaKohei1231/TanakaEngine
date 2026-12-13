#include "Object3DRenderer.h"
#include "engine/graphics/DirectXCore.h"
#include "engine/utility/Logger.h"
#include <cassert>

using namespace Logger;
using namespace Microsoft::WRL;

void Object3DRenderer::Initialize(DirectXCore *directXCore, std::ostream &log) {
	assert(directXCore);

	directXCore_ = directXCore;

	CreateRootSignature(log);
	CreateGraphicsPipeline(log);
}

void Object3DRenderer::PreDraw(D3D12_GPU_VIRTUAL_ADDRESS lightAddress) {
	const auto &commandList = directXCore_->GetCommandList();

	// 共通描画設定
	commandList->SetGraphicsRootSignature(rootSignature_.Get());

	commandList->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);

	// 平行光源
	commandList->SetGraphicsRootConstantBufferView(3, lightAddress);
}

void Object3DRenderer::SetBlendMode(int32_t blendMode) {
	assert(0 <= blendMode);
	assert(blendMode < BLEND_MODE_COUNT);

	directXCore_->GetCommandList()->SetPipelineState(graphicsPipelineStates_.at(blendMode).Get());
}

void Object3DRenderer::PreDrawWireframe(D3D12_GPU_VIRTUAL_ADDRESS lightAddress) {
	const auto &commandList = directXCore_->GetCommandList();

	commandList->SetGraphicsRootSignature(rootSignature_.Get());

	commandList->SetPipelineState(emitterLinePipelineState_.Get());

	commandList->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_LINELIST);

	commandList->SetGraphicsRootConstantBufferView(3, lightAddress);
}

void Object3DRenderer::CreateRootSignature(std::ostream &log) {
	const auto &device = directXCore_->GetDevice();

	HRESULT hr = S_OK;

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

	hr = D3D12SerializeRootSignature(
		&descriptionRootSignature,
		D3D_ROOT_SIGNATURE_VERSION_1,
		signatureBlob.GetAddressOf(),
		errorBlob.GetAddressOf()
	);

	if (FAILED(hr)) {
		Log(log, reinterpret_cast<char *>(errorBlob->GetBufferPointer()));
		assert(false);
	}

	// バイナリを元に生成
	hr = device->CreateRootSignature(
		0,
		signatureBlob->GetBufferPointer(),
		signatureBlob->GetBufferSize(),
		IID_PPV_ARGS(rootSignature_.GetAddressOf())
	);

	assert(SUCCEEDED(hr));
}

void Object3DRenderer::CreateGraphicsPipeline(std::ostream &log) {

	const auto &device = directXCore_->GetDevice();
	const auto &dxcUtils = directXCore_->GetDxcUtils();
	const auto &dxcCompiler = directXCore_->GetDxcCompiler();
	const auto &includeHandler = directXCore_->GetIncludeHandler();

	HRESULT hr = S_OK;


	// InputLayout
	D3D12_INPUT_ELEMENT_DESC inputElementDescs[3] = {};
	inputElementDescs[0].SemanticName = "POSITION";
	inputElementDescs[0].SemanticIndex = 0;
	inputElementDescs[0].Format = DXGI_FORMAT_R32G32B32A32_FLOAT;
	inputElementDescs[0].AlignedByteOffset = D3D12_APPEND_ALIGNED_ELEMENT;
	inputElementDescs[1].SemanticName = "TEXCOORD";
	inputElementDescs[1].SemanticIndex = 0;
	inputElementDescs[1].Format = DXGI_FORMAT_R32G32_FLOAT;
	inputElementDescs[1].AlignedByteOffset = D3D12_APPEND_ALIGNED_ELEMENT;
	inputElementDescs[2].SemanticName = "NORMAL";
	inputElementDescs[2].SemanticIndex = 0;
	inputElementDescs[2].Format = DXGI_FORMAT_R32G32B32_FLOAT;
	inputElementDescs[2].AlignedByteOffset = D3D12_APPEND_ALIGNED_ELEMENT;
	D3D12_INPUT_LAYOUT_DESC inputLayoutDesc{};
	inputLayoutDesc.pInputElementDescs = inputElementDescs;
	inputLayoutDesc.NumElements = _countof(inputElementDescs);

	// BlendStateの設定
	std::vector<D3D12_BLEND_DESC> blendDescs{};
	blendDescs.reserve(BLEND_MODE_COUNT);

	for (int32_t blendMode = 0; blendMode < BLEND_MODE_COUNT; ++blendMode) {
		blendDescs.push_back(CreateBlendDesc(static_cast<BlendMode>(blendMode)));
	}

	// RasterizerStateの設定
	D3D12_RASTERIZER_DESC rasterizerDesc{};
	// 裏面（時計回り）を表示しない
	rasterizerDesc.CullMode = D3D12_CULL_MODE_NONE;
	// 三角形の中を塗りつぶす
	rasterizerDesc.FillMode = D3D12_FILL_MODE_SOLID;

	// Shaderをコンパイルする
	ComPtr<IDxcBlob> vertexShaderBlob = CompileShader(
		L"resources/shaders/Object3D.VS.hlsl", L"vs_6_0",
		dxcUtils.Get(),
		dxcCompiler.Get(),
		includeHandler.Get(),
		log
	);

	assert(vertexShaderBlob != nullptr);

	ComPtr<IDxcBlob> pixelShaderBlob = CompileShader(
	    L"resources/shaders/Object3D.PS.hlsl", L"ps_6_0", dxcUtils.Get(), dxcCompiler.Get(), includeHandler.Get(), log);
	assert(pixelShaderBlob != nullptr);

	// DepthStencilStateの設定
	D3D12_DEPTH_STENCIL_DESC depthStencilDesc{};

	// Depthの機能を有効化する
	depthStencilDesc.DepthEnable = true;

	// 書き込み
	depthStencilDesc.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ALL;

	// 比較関数はLessEqual。つまり、近ければ描画される
	depthStencilDesc.DepthFunc = D3D12_COMPARISON_FUNC_LESS_EQUAL;

	// PSOの設定
	graphicsPipelineStates_.resize(BLEND_MODE_COUNT);

	for (int32_t blendMode = 0; blendMode < BLEND_MODE_COUNT; ++blendMode) {
		D3D12_GRAPHICS_PIPELINE_STATE_DESC graphicsPipelineStateDesc{};
		graphicsPipelineStateDesc.pRootSignature = rootSignature_.Get();
		graphicsPipelineStateDesc.InputLayout = inputLayoutDesc;
		graphicsPipelineStateDesc.VS = {vertexShaderBlob->GetBufferPointer(), vertexShaderBlob->GetBufferSize()};
		graphicsPipelineStateDesc.PS = {pixelShaderBlob->GetBufferPointer(), pixelShaderBlob->GetBufferSize()};
		graphicsPipelineStateDesc.BlendState = blendDescs[blendMode];
		graphicsPipelineStateDesc.RasterizerState = rasterizerDesc;
		graphicsPipelineStateDesc.NumRenderTargets = 1;
		graphicsPipelineStateDesc.RTVFormats[0] = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
		graphicsPipelineStateDesc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
		graphicsPipelineStateDesc.SampleDesc.Count = 1;
		graphicsPipelineStateDesc.SampleMask = D3D12_DEFAULT_SAMPLE_MASK;

		// DepthStencilの設定
		graphicsPipelineStateDesc.DepthStencilState = depthStencilDesc;
		graphicsPipelineStateDesc.DSVFormat = DXGI_FORMAT_D24_UNORM_S8_UINT;

		// 実際に生成
		hr = device->CreateGraphicsPipelineState(
			&graphicsPipelineStateDesc,
			IID_PPV_ARGS(graphicsPipelineStates_[blendMode].GetAddressOf())
		);

		assert(SUCCEEDED(hr));
	}

	// ===========================================================
	// Emitter範囲表示用のLine PSO
	// ===========================================================

	D3D12_GRAPHICS_PIPELINE_STATE_DESC emitterLinePipelineDesc{};

	emitterLinePipelineDesc.pRootSignature = rootSignature_.Get();
	emitterLinePipelineDesc.InputLayout = inputLayoutDesc;

	emitterLinePipelineDesc.VS = {vertexShaderBlob->GetBufferPointer(), vertexShaderBlob->GetBufferSize()};
	emitterLinePipelineDesc.PS = {pixelShaderBlob->GetBufferPointer(), pixelShaderBlob->GetBufferSize()};

	// ブレンドなし
	emitterLinePipelineDesc.BlendState = CreateBlendDesc(BLEND_MODE_NONE);

	// 通常のRasterizer設定を利用
	emitterLinePipelineDesc.RasterizerState = rasterizerDesc;

	// DepthTestは維持し、Depthには書き込まない
	D3D12_DEPTH_STENCIL_DESC emitterLineDepthDesc = depthStencilDesc;
	emitterLineDepthDesc.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ZERO;

	emitterLinePipelineDesc.DepthStencilState = emitterLineDepthDesc;

	// 今回はLINEトポロジーを使用
	emitterLinePipelineDesc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_LINE;

	emitterLinePipelineDesc.NumRenderTargets = 1;
	emitterLinePipelineDesc.RTVFormats[0] = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;

	emitterLinePipelineDesc.DSVFormat = DXGI_FORMAT_D24_UNORM_S8_UINT;

	emitterLinePipelineDesc.SampleDesc.Count = 1;
	emitterLinePipelineDesc.SampleMask = D3D12_DEFAULT_SAMPLE_MASK;

	// PSO生成
	hr = device->CreateGraphicsPipelineState(
		&emitterLinePipelineDesc,
		IID_PPV_ARGS(emitterLinePipelineState_.GetAddressOf())
	);

	assert(SUCCEEDED(hr));
	(void)hr;
}
