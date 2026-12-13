#include <Windows.h>
#include <cstdint>
#include <string>
#include <format>
#include <filesystem>
#include <fstream>
#include <chrono>
#include <d3d12.h>
#include <dxgi1_6.h>
#include <cassert>
#include <dbghelp.h>
#include <strsafe.h>
#include <dxcapi.h>
#include"Matrix4x4.h"
#include"externals/DirectXTex/DirectXTex.h"
#include "externals/DirectXTex/d3dx12.h"
#define _USE_MATH_DEFINES
#include <math.h>
#include <cmath>
#include "Vector2.h"
#include <sstream>
#include <vector>
#include <cstring>
#include <wrl.h>
#include <xaudio2.h>
#define DIRECTINPUT_VERSION 0x0800 // DirectInputのバージョン指定
#include <dinput.h>
#include <Xinput.h>
#include <unordered_map>
#include "engine/camera/DebugCamera.h"
#include "engine/input/Input.h"
#include "engine/platform/Window.h"
#include "engine/utility/Logger.h"
#include "engine/utility/StringUtility.h"
#include "engine/graphics/DirectXCore.h"
#include "engine/debug/DirectXResourceLeakChecker.h"
#include "ParticleSystem.h"
#include "Vector4.h"
#include "ParticleEmitter.h"
#include "GraphicsUtility.h"
#include "SpriteRenderer.h"
#include "Sprite.h"
#include "TextureManager.h"
#include "Object3DRenderer.h"
#include "ModelData.h"
#include "ModelManager.h"
#include "Object3D.h"
#include <memory>


#pragma comment(lib, "d3d12.lib")
#pragma comment(lib, "dxgi.lib")
#pragma comment(lib, "Dbghelp.lib")
#pragma comment(lib, "dxcompiler.lib")
#pragma comment(lib, "xaudio2.lib")
#pragma comment(lib, "xinput.lib")

#ifdef USE_IMGUI

#include"externals/imgui/imgui.h"
#include"externals/imgui/imgui_impl_dx12.h"
#include"externals/imgui/imgui_impl_win32.h"

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

#endif // USE_IMGUI

using namespace Logger;
using namespace StringUtility;

// チャンクヘッダ
struct ChunkHeader {
	char id[4];   // チャンク毎のID
	int32_t size; // チャンクサイズ
};

// RIFFヘッダチャンク
struct RiffHeader {
	ChunkHeader chunk; // "RIFF"
	char type[4];      // "WAVE"
};

// FMTチャンク
struct FormatChunk {
	ChunkHeader chunk; // "fmt "
	WAVEFORMATEX fmt;  // 波形フォーマット
};

// 音声データ
struct SoundData {
	// 波形フォーマット
	WAVEFORMATEX wfex;
	// バッファの先頭アドレス
	BYTE *pBuffer;
	// バッファのサイズ
	unsigned int bufferSize;
};

struct EmitterInstance {
	// Emitter本体
	ParticleEmitter emitter;

	// ワイヤーフレーム用WVP
	Microsoft::WRL::ComPtr<ID3D12Resource> wvpResource;
	TransformationMatrix *wvpData = nullptr;
};

// ログファイル作成関数
std::ofstream CreateLogFile() {
	// ログのディレクトリを用意
	std::filesystem::create_directory("logs");

	// 現在時刻の取得(UTC時刻)
	std::chrono::system_clock::time_point now = std::chrono::system_clock::now();

	// コンマ秒を削る
	std::chrono::time_point<std::chrono::system_clock, std::chrono::seconds> nowSeconds = std::chrono::time_point_cast<std::chrono::seconds>(now);

	// 日本時間に変換
	std::chrono::zoned_time localTime{std::chrono::current_zone(), nowSeconds};

	// formatを使って年月日_時分秒の文字列に変換
	std::string dateString = std::format("{:%Y%m%d_%H%M%S}", localTime);

	// 時刻を使ってファイル名を決定
	std::string logFilePath = std::string("logs/") + dateString + ".log";

	// ファイルを作って書き込み準備
	std::ofstream logStream(logFilePath);

	return logStream;
}

static LONG WINAPI ExportDump(EXCEPTION_POINTERS* exception){
	// 時刻を取得して、時刻を名前に入れたファイルを作成。Dumpsディレクトリ以下に出力
	SYSTEMTIME time;
	GetLocalTime(&time);
	wchar_t filePath[MAX_PATH] = {0};
	CreateDirectory(L"./Dumps", nullptr);
	StringCchPrintfW(filePath, MAX_PATH, L"./Dumps/%04d-%02d%02d-%02d%02d.dmp", time.wYear, time.wMonth, time.wDay, time.wHour, time.wMinute);

	HANDLE dumpFileHandle = CreateFile(filePath, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_WRITE | FILE_SHARE_READ, 0, CREATE_ALWAYS, 0, 0);

	// processIDとクラッシュの発生したthreadIDを取得
	DWORD processId = GetCurrentProcessId();
	DWORD threadId = GetCurrentThreadId();

	// 設定情報を入力
	MINIDUMP_EXCEPTION_INFORMATION minidumpInformation{0};
	minidumpInformation.ThreadId = threadId;
	minidumpInformation.ExceptionPointers = exception;
	minidumpInformation.ClientPointers = TRUE;

	// Dumpの出力。minidumpNormalは必要最低限の情報を出力するフラグ
	MiniDumpWriteDump(GetCurrentProcess(), processId, dumpFileHandle, MiniDumpNormal, &minidumpInformation, nullptr, nullptr);

	// 他に関連付けられているSEH例外ハンドラがあれば実行。通常はプロセスを終了する
	return EXCEPTION_EXECUTE_HANDLER;
}


SoundData SoundLoadWave(const char *filename) {
	// ファイル入力ストリームのインスタンス
	std::ifstream file;

	// .wavファイルをバイナリモードで開く
	file.open(filename, std::ios_base::binary);

	// ファイルオープン失敗を検出する
	assert(file.is_open());

	// RIFFヘッダーの読み込み
	RiffHeader riff{};
	file.read(reinterpret_cast<char *>(&riff), sizeof(riff));

	// ファイルがRIFFかチェック
	if (strncmp(riff.chunk.id, "RIFF", 4) != 0) {
		assert(0);
	}

	// タイプがWAVEかチェック
	if (strncmp(riff.type, "WAVE", 4) != 0) {
		assert(0);
	}

	// Formatチャンクの読み込み
	FormatChunk format{};

	// チャンクヘッダーの確認
	file.read(reinterpret_cast<char *>(&format.chunk), sizeof(ChunkHeader));
	if (strncmp(format.chunk.id, "fmt ", 4) != 0) {
		assert(0);
	}

	// チャンク本体の読み込み
	assert(format.chunk.size <= sizeof(format.fmt));
	file.read(reinterpret_cast<char *>(&format.fmt), format.chunk.size);

	// Dataチャンクの読み込み
	ChunkHeader data{};
	file.read(reinterpret_cast<char *>(&data), sizeof(data));

	// JUNKチャンクを検出した場合
	if (strncmp(data.id, "JUNK", 4) == 0) {
		// 読み取り位置をJUNKチャンクの終わりまで進める
		file.seekg(data.size, std::ios_base::cur);

		// 再読み込み
		file.read(reinterpret_cast<char *>(&data), sizeof(data));
	}

	if (strncmp(data.id, "data", 4) != 0) {
		assert(0);
	}

	// Dataチャンクのデータ部（波形データ）の読み込み
	char *pBuffer = new char[data.size];
	file.read(pBuffer, data.size);

	// Waveファイルを閉じる
	file.close();

	// returnする為の音声データ
	SoundData soundData = {};

	soundData.wfex = format.fmt;
	soundData.pBuffer = reinterpret_cast<BYTE *>(pBuffer);
	soundData.bufferSize = data.size;

	return soundData;
}


// 音声データ解放
void SoundUnload(SoundData *soundData) {
	// バッファのメモリを解放
	delete[] soundData->pBuffer;

	soundData->pBuffer = 0;
	soundData->bufferSize = 0;
	soundData->wfex = {};
}

// 音声再生
void SoundPlayWave(IXAudio2 *xAudio2, const SoundData &soundData) {
	HRESULT result;

	// 波形フォーマットを元にSourceVoiceの生成
	IXAudio2SourceVoice *pSourceVoice = nullptr;
	result = xAudio2->CreateSourceVoice(&pSourceVoice, &soundData.wfex);
	assert(SUCCEEDED(result));

	// 再生する波形データの設定
	XAUDIO2_BUFFER buf{};
	buf.pAudioData = soundData.pBuffer;
	buf.AudioBytes = soundData.bufferSize;
	buf.Flags = XAUDIO2_END_OF_STREAM;

	// 波形データの再生
	result = pSourceVoice->SubmitSourceBuffer(&buf);
	assert(SUCCEEDED(result));

	result = pSourceVoice->Start();
	assert(SUCCEEDED(result));
}


EmitterInstance CreateEmitterInstance(const Microsoft::WRL::ComPtr<ID3D12Device> &device, const Vector3 &position) {
	EmitterInstance instance{};

	// Emitterの初期化
	instance.emitter.Initialize(position, 3, 0.5f);

	// ワイヤーフレーム用WVPリソース
	instance.wvpResource = CreateBufferResource(device, sizeof(TransformationMatrix));

	// WVPリソースをMap
	HRESULT hr = instance.wvpResource->Map(0, nullptr, reinterpret_cast<void **>(&instance.wvpData));

	assert(SUCCEEDED(hr));
	(void)hr;

	// 初期値
	instance.wvpData->WVP = Matrix4x4::MakeIdentity4x4();

	instance.wvpData->world = Matrix4x4::MakeIdentity4x4();

	return instance;
}



// Windowsアプリでのエントリーポイント(main関数)
int WINAPI WinMain(_In_ HINSTANCE, _In_opt_ HINSTANCE, _In_ LPSTR, _In_ int) {
	CoInitializeEx(0, COINIT_MULTITHREADED);

	DirectXResourceLeakChecker leakCheck;

	// ログファイルの作成
	std::ofstream log = CreateLogFile();

	// 誰も捕捉できなかった場合に捕捉する関数を登録
	SetUnhandledExceptionFilter(ExportDump);

	std::unique_ptr<Window> window = std::make_unique<Window>();
	window->Initialize();

	// DirectXの基礎初期化
	std::unique_ptr<DirectXCore> directXCore = std::make_unique<DirectXCore>();
	directXCore->Initialize(log, window.get());

	// テクスチャマネージャーの初期化
	TextureManager &textureManager = TextureManager::GetInstance();
	textureManager.Initialize(directXCore.get());

	// スプライト共通描画処理の初期化
	SpriteRenderer spriteRenderer;
	spriteRenderer.Initialize(directXCore.get(), log);

	// 3Dオブジェクト共通描画処理の初期化
	Object3DRenderer object3DRenderer;
	object3DRenderer.Initialize(directXCore.get(), log);

	// モデルマネージャーの初期化
	ModelManager &modelManager = ModelManager::GetInstance();
	modelManager.Initialize(directXCore.get());

	// DirectXCoreが管理するリソースを参照
	const auto &device = directXCore->GetDevice();
	const auto &commandQueue = directXCore->GetCommandQueue();
	const auto &commandAllocator = directXCore->GetCommandAllocator();
	const auto &commandList = directXCore->GetCommandList();

	const auto &srvDescriptorHeap = directXCore->GetSrvDescriptorHeap();

	const uint32_t descriptorSizeSRV = directXCore->GetDescriptorSizeSRV();

	const auto &dxcUtils = directXCore->GetDxcUtils();
	const auto &dxcCompiler = directXCore->GetDxcCompiler();
	const auto &includeHandler = directXCore->GetIncludeHandler();

	// 後続処理で使用するHRESULT
	HRESULT hr = S_OK;

	// ===========================================================
	// Particle用RootSignatureの作成
	// ===========================================================

	// Particle用RootSignatureDesc
	D3D12_ROOT_SIGNATURE_DESC particleRootSignatureDesc{};
	particleRootSignatureDesc.Flags = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;

	// Particle用RootParameter
	D3D12_ROOT_PARAMETER particleRootParameters[3] = {};

	// Material用CBV
	particleRootParameters[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
	particleRootParameters[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
	particleRootParameters[0].Descriptor.ShaderRegister = 0;

	// Instancing用SRVのDescriptorRange
	D3D12_DESCRIPTOR_RANGE descriptorRangeForInstancing[1] = {};

	descriptorRangeForInstancing[0].BaseShaderRegister = 0;                      // 0から始まる
	descriptorRangeForInstancing[0].NumDescriptors = 1;                          // 数は1つ
	descriptorRangeForInstancing[0].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV; // SRVを使う
	descriptorRangeForInstancing[0].OffsetInDescriptorsFromTableStart = D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND;

	// Instancing用DescriptorTable
	particleRootParameters[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE; // DescriptorTableを使う
	particleRootParameters[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_VERTEX;          // VertexShaderで使う
	particleRootParameters[1].DescriptorTable.pDescriptorRanges = descriptorRangeForInstancing; // Tableの中身の配列を指定
	particleRootParameters[1].DescriptorTable.NumDescriptorRanges = _countof(descriptorRangeForInstancing); // Tableで利用する数

	// Texture用SRVのDescriptorRange
	D3D12_DESCRIPTOR_RANGE particleTextureDescriptorRange[1] = {};

	particleTextureDescriptorRange[0].BaseShaderRegister = 0;
	particleTextureDescriptorRange[0].NumDescriptors = 1;
	particleTextureDescriptorRange[0].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
	particleTextureDescriptorRange[0].OffsetInDescriptorsFromTableStart = D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND;

	// Texture用DescriptorTable
	particleRootParameters[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
	particleRootParameters[2].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
	particleRootParameters[2].DescriptorTable.pDescriptorRanges = particleTextureDescriptorRange;
	particleRootParameters[2].DescriptorTable.NumDescriptorRanges = _countof(particleTextureDescriptorRange);

	// RootParameterを登録
	particleRootSignatureDesc.pParameters = particleRootParameters;
	particleRootSignatureDesc.NumParameters = _countof(particleRootParameters);

	// Particle専用StaticSampler
	D3D12_STATIC_SAMPLER_DESC particleStaticSamplers[1] = {};

	particleStaticSamplers[0].Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
	particleStaticSamplers[0].AddressU = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
	particleStaticSamplers[0].AddressV = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
	particleStaticSamplers[0].AddressW = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
	particleStaticSamplers[0].ComparisonFunc = D3D12_COMPARISON_FUNC_NEVER;
	particleStaticSamplers[0].MaxLOD = D3D12_FLOAT32_MAX;
	particleStaticSamplers[0].ShaderRegister = 0;
	particleStaticSamplers[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

	particleRootSignatureDesc.pStaticSamplers = particleStaticSamplers;
	particleRootSignatureDesc.NumStaticSamplers = _countof(particleStaticSamplers);

	// RootSignatureをシリアライズ
	Microsoft::WRL::ComPtr<ID3DBlob> particleSignatureBlob;
	Microsoft::WRL::ComPtr<ID3DBlob> particleErrorBlob;

	hr = D3D12SerializeRootSignature(&particleRootSignatureDesc, D3D_ROOT_SIGNATURE_VERSION_1, particleSignatureBlob.GetAddressOf(), particleErrorBlob.GetAddressOf());

	if (FAILED(hr)) {
		if (particleErrorBlob != nullptr) {
			Log(log, reinterpret_cast<char *>(particleErrorBlob->GetBufferPointer()));
		}
		assert(false);
	}

	// Particle用RootSignatureを生成
	Microsoft::WRL::ComPtr<ID3D12RootSignature> particleRootSignature;

	hr = device->CreateRootSignature(0, particleSignatureBlob->GetBufferPointer(), particleSignatureBlob->GetBufferSize(), IID_PPV_ARGS(particleRootSignature.GetAddressOf()));

	assert(SUCCEEDED(hr));

	// ===========================================================
	// Particle用GraphicsPipelineStateの作成
	// ===========================================================

	// Particle用InputLayout
	D3D12_INPUT_ELEMENT_DESC particleInputElementDescs[3] = {};

	particleInputElementDescs[0].SemanticName = "POSITION";
	particleInputElementDescs[0].Format = DXGI_FORMAT_R32G32B32A32_FLOAT;
	particleInputElementDescs[0].AlignedByteOffset = D3D12_APPEND_ALIGNED_ELEMENT;

	particleInputElementDescs[1].SemanticName = "TEXCOORD";
	particleInputElementDescs[1].Format = DXGI_FORMAT_R32G32_FLOAT;
	particleInputElementDescs[1].AlignedByteOffset = D3D12_APPEND_ALIGNED_ELEMENT;

	particleInputElementDescs[2].SemanticName = "NORMAL";
	particleInputElementDescs[2].Format = DXGI_FORMAT_R32G32B32_FLOAT;
	particleInputElementDescs[2].AlignedByteOffset = D3D12_APPEND_ALIGNED_ELEMENT;

	D3D12_INPUT_LAYOUT_DESC particleInputLayoutDesc{};
	particleInputLayoutDesc.pInputElementDescs = particleInputElementDescs;
	particleInputLayoutDesc.NumElements = _countof(particleInputElementDescs);

	// Particle用BlendState
	D3D12_BLEND_DESC particleBlendDesc = CreateBlendDesc(BLEND_MODE_ADD);

	// Particle用RasterizerState
	D3D12_RASTERIZER_DESC particleRasterizerDesc{};
	particleRasterizerDesc.CullMode = D3D12_CULL_MODE_NONE;
	particleRasterizerDesc.FillMode = D3D12_FILL_MODE_SOLID;

	// Particle用DepthStencilState
	D3D12_DEPTH_STENCIL_DESC particleDepthStencilDesc{};
	particleDepthStencilDesc.DepthEnable = true;
	particleDepthStencilDesc.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ZERO;
	particleDepthStencilDesc.DepthFunc = D3D12_COMPARISON_FUNC_LESS_EQUAL;

	// Particle用VertexShaderのコンパイル
	Microsoft::WRL::ComPtr<IDxcBlob> particleVertexShaderBlob = CompileShader(L"resources/shaders/Particle.VS.hlsl", L"vs_6_0", dxcUtils.Get(), dxcCompiler.Get(), includeHandler.Get(), log);

	assert(particleVertexShaderBlob != nullptr);

	// Particle用PixelShaderのコンパイル
	Microsoft::WRL::ComPtr<IDxcBlob> particlePixelShaderBlob = CompileShader(L"resources/shaders/Particle.PS.hlsl", L"ps_6_0", dxcUtils.Get(), dxcCompiler.Get(), includeHandler.Get(), log);

	assert(particlePixelShaderBlob != nullptr);

	// Particle用PSOの設定
	D3D12_GRAPHICS_PIPELINE_STATE_DESC particlePipelineStateDesc{};

	particlePipelineStateDesc.pRootSignature = particleRootSignature.Get();
	particlePipelineStateDesc.InputLayout = particleInputLayoutDesc;
	particlePipelineStateDesc.VS = {particleVertexShaderBlob->GetBufferPointer(), particleVertexShaderBlob->GetBufferSize()};
	particlePipelineStateDesc.PS = {particlePixelShaderBlob->GetBufferPointer(), particlePixelShaderBlob->GetBufferSize()};

	particlePipelineStateDesc.BlendState = particleBlendDesc;
	particlePipelineStateDesc.RasterizerState = particleRasterizerDesc;
	particlePipelineStateDesc.DepthStencilState = particleDepthStencilDesc;

	particlePipelineStateDesc.NumRenderTargets = 1;
	particlePipelineStateDesc.RTVFormats[0] = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
	particlePipelineStateDesc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
	particlePipelineStateDesc.SampleDesc.Count = 1;
	particlePipelineStateDesc.SampleMask = D3D12_DEFAULT_SAMPLE_MASK;
	particlePipelineStateDesc.DSVFormat = DXGI_FORMAT_D24_UNORM_S8_UINT;

	// Particle用PSOを生成
	Microsoft::WRL::ComPtr<ID3D12PipelineState> particlePipelineState;

	hr = device->CreateGraphicsPipelineState(&particlePipelineStateDesc, IID_PPV_ARGS(particlePipelineState.GetAddressOf()));

	assert(SUCCEEDED(hr));

	// マテリアル用のリソースを作る。今回はcolorを1つ分のサイズを用意する
	Microsoft::WRL::ComPtr<ID3D12Resource> materialResource = CreateBufferResource(device, sizeof(Material));

	// マテリアルにデータを書き込む。
	Material *materialData = nullptr;

	// 書き込むためのアドレスを取得
	materialResource->Map(0, nullptr, reinterpret_cast<void **>(&materialData));

	// 今回は赤を書き込んでみる
	materialData->color = {1.0f, 1.0f, 1.0f, 1.0f};

	// 初期ライティング方式はHalf Lambert
	materialData->lightingType = LIGHTING_HALF_LAMBERT;

	materialData->uvTransform = Matrix4x4::MakeIdentity4x4();



	// 平行光源用のリソースを作る
	Microsoft::WRL::ComPtr<ID3D12Resource> directionalLightResource = CreateBufferResource(device, sizeof(DirectionalLight));

	// データを書き込む
	DirectionalLight *directionalLightData = nullptr;

	// 書き込むためのアドレスを取得
	directionalLightResource->Map(0, nullptr, reinterpret_cast<void **>(&directionalLightData));

	// デフォルト値
	directionalLightData->color = {1.0f, 1.0f, 1.0f, 1.0f};
	directionalLightData->direction = {0.0f, -1.0f, 0.0f};
	directionalLightData->intensity = 1.0f;


	// Particle用モデルの作成
	MeshData particleMeshData{};
	particleMeshData.name = "particle";

	// 左上
	particleMeshData.vertices.push_back({{1.0f, 1.0f, 0.0f, 1.0f}, {0.0f, 0.0f}, {0.0f, 0.0f, 1.0f}});

	// 右上
	particleMeshData.vertices.push_back({{-1.0f, 1.0f, 0.0f, 1.0f}, {1.0f, 0.0f}, {0.0f, 0.0f, 1.0f}});

	// 左下
	particleMeshData.vertices.push_back({{1.0f, -1.0f, 0.0f, 1.0f}, {0.0f, 1.0f}, {0.0f, 0.0f, 1.0f}});

	// 右上
	particleMeshData.vertices.push_back({{-1.0f, 1.0f, 0.0f, 1.0f}, {1.0f, 0.0f}, {0.0f, 0.0f, 1.0f}});

	// 左下
	particleMeshData.vertices.push_back({{1.0f, -1.0f, 0.0f, 1.0f}, {0.0f, 1.0f}, {0.0f, 0.0f, 1.0f}});

	// 右下
	particleMeshData.vertices.push_back({{-1.0f, -1.0f, 0.0f, 1.0f}, {1.0f, 1.0f}, {0.0f, 0.0f, 1.0f}});

	// Particle用VertexBufferの作成
	MeshResource particleMeshResource = CreateMeshResource(device, particleMeshData);

	// Emitter範囲表示用のメッシュ
	MeshData emitterWireMeshData = CreateWireBoxMeshData();

	MeshResource emitterWireMeshResource = CreateMeshResource(device, emitterWireMeshData);

	// ===========================================================
	// Instancing用Resourceの作成
	// ===========================================================

	// Instancing用のTransformationMatrixリソースを作る
	Microsoft::WRL::ComPtr<ID3D12Resource> instancingResource = CreateBufferResource(device, sizeof(ParticleForGPU) * ParticleSystem::kNumMaxInstance);

	// 書き込むためのアドレスを取得
	ParticleForGPU *instancingData = nullptr;


	hr = instancingResource->Map(0, nullptr, reinterpret_cast<void **>(&instancingData));

	assert(SUCCEEDED(hr));

	// 単位行列を書き込んでおく
	for (uint32_t index = 0; index < ParticleSystem::kNumMaxInstance; ++index) {
		instancingData[index].WVP = Matrix4x4::MakeIdentity4x4();
		instancingData[index].world = Matrix4x4::MakeIdentity4x4();
		instancingData[index].color = {1.0f, 1.0f, 1.0f, 1.0f};
	}

	// テクスチャ転送用のコマンドリストを準備
	hr = commandAllocator->Reset();
	assert(SUCCEEDED(hr));

	hr = commandList->Reset(commandAllocator.Get(), nullptr);
	assert(SUCCEEDED(hr));

	// テクスチャの読み込み
	textureManager.LoadTexture("resources/uvChecker.png");
	textureManager.LoadTexture("resources/monsterBall.png");
	textureManager.LoadTexture("resources/checkerBoard.png");
	textureManager.LoadTexture("resources/white1x1.png");
	textureManager.LoadTexture("resources/fence.png");
	textureManager.LoadTexture("resources/circle.png");

	// モデルの読み込み
	modelManager.LoadModel("resources/plane.obj");

	modelManager.CreateModel("sphere", CreateSphereModelData(16, 1.0f), {"resources/uvChecker.png"});

	modelManager.LoadModel("resources/multiMesh.obj", {"resources/uvChecker.png"});

	modelManager.LoadModel("resources/multiMaterial.obj", {"resources/uvChecker.png", "resources/monsterBall.png"});

	modelManager.LoadModel("resources/teapot.obj", {"resources/checkerBoard.png"});

	modelManager.LoadModel("resources/bunny.obj", {"resources/uvChecker.png"});

	modelManager.LoadModel("resources/suzanne.obj", {"resources/white1x1.png"});

	modelManager.LoadModel("resources/fence.obj", {"resources/fence.png"});

	// 転送コマンドの記録を終了
	hr = commandList->Close();
	assert(SUCCEEDED(hr));

	// 転送コマンドの実行
	ID3D12CommandList *commandLists[] = {commandList.Get()};

	commandQueue->ExecuteCommandLists(1, commandLists);

	// GPUの処理完了を待機
	directXCore->WaitForGPU();

	// 中間リソースの解放
	textureManager.ReleaseIntermediateResources();

	// 最初の描画フレームに向けてリセット
	hr = commandAllocator->Reset();
	assert(SUCCEEDED(hr));

	hr = commandList->Reset(commandAllocator.Get(), nullptr);
	assert(SUCCEEDED(hr));

	D3D12_SHADER_RESOURCE_VIEW_DESC instancingSrvDesc{};

	instancingSrvDesc.Format = DXGI_FORMAT_UNKNOWN;

	instancingSrvDesc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;

	instancingSrvDesc.ViewDimension = D3D12_SRV_DIMENSION_BUFFER;

	instancingSrvDesc.Buffer.FirstElement = 0;
	instancingSrvDesc.Buffer.Flags = D3D12_BUFFER_SRV_FLAG_NONE;

	instancingSrvDesc.Buffer.NumElements = ParticleSystem::kNumMaxInstance;

	instancingSrvDesc.Buffer.StructureByteStride = sizeof(ParticleForGPU);

	// SRVの1番を使用
	D3D12_CPU_DESCRIPTOR_HANDLE instancingSrvHandleCPU = GetCPUDescriptorHandle(srvDescriptorHeap, descriptorSizeSRV, 1);

	D3D12_GPU_DESCRIPTOR_HANDLE instancingSrvHandleGPU = GetGPUDescriptorHandle(srvDescriptorHeap, descriptorSizeSRV, 1);

	// SRVの生成
	device->CreateShaderResourceView(instancingResource.Get(), &instancingSrvDesc, instancingSrvHandleCPU);


// Emitterのワイヤーフレーム用テクスチャ
	auto white1x1TextureSrvHandleGPU = textureManager.GetSrvHandleGPU(textureManager.GetTextureIndexByFilePath("resources/white1x1.png"));

	// Particle用テクスチャ
	auto circleSrvHandleGPU = textureManager.GetSrvHandleGPU(textureManager.GetTextureIndexByFilePath("resources/circle.png"));


	ParticleDrawContext particleDrawContext{};

	particleDrawContext.commandList = commandList.Get();
	particleDrawContext.rootSignature = particleRootSignature.Get();
	particleDrawContext.pipelineState = particlePipelineState.Get();
	particleDrawContext.vertexBufferView = particleMeshResource.vertexBufferView;
	particleDrawContext.materialBufferAddress = materialResource->GetGPUVirtualAddress();
	particleDrawContext.instancingSrvHandleGPU = instancingSrvHandleGPU;
	particleDrawContext.textureSrvHandleGPU = circleSrvHandleGPU;
	particleDrawContext.vertexCount = static_cast<uint32_t>(particleMeshResource.vertices.size());



	// ===========================================================
	// XAudio2の初期化
	// ===========================================================

	// XAudio2エンジンのインスタンスを生成
	Microsoft::WRL::ComPtr<IXAudio2> xAudio2;
	hr = XAudio2Create(xAudio2.GetAddressOf(), 0, XAUDIO2_DEFAULT_PROCESSOR);
	assert(SUCCEEDED(hr));

	// マスターボイスを生成
	IXAudio2MasteringVoice *masterVoice = nullptr;
	hr = xAudio2->CreateMasteringVoice(&masterVoice);
	assert(SUCCEEDED(hr));

	// 音声読み込み
	SoundData soundData1 = SoundLoadWave("resources/Alarm01.wav");

	// 音声再生
	SoundPlayWave(xAudio2.Get(), soundData1);



	// Inputの初期化
	Input::GetInstance()->Initialize(window.get());


	// ===========================================================
	// ゲーム用変数の宣言
	// ===========================================================


	Sprite sprite;
	sprite.Initialize(&spriteRenderer, "resources/uvChecker.png");

	sprite.SetPosition({0.0f, 0.0f});
	sprite.SetSize({256.0f, 256.0f});
	sprite.SetRotation(0.0f);
	sprite.SetColor({1.0f, 1.0f, 1.0f, 1.0f});
		
	#ifdef USE_IMGUI

	Transform uvTransformSprite{};
	uvTransformSprite.scale = {1.0f, 1.0f, 1.0f};
	uvTransformSprite.rotate = {0.0f, 0.0f, 0.0f};
	uvTransformSprite.translate = {0.0f, 0.0f, 0.0f};

	#endif

	// Particleの初期化
	ParticleSystem particleSystem{};
	particleSystem.Initialize();

	// Emitter一覧
	std::vector<EmitterInstance> emitterInstances;

	// 最初のEmitterを1個生成
	emitterInstances.push_back(CreateEmitterInstance(device, {0.0f, 0.0f, 0.0f}));

	std::vector<std::unique_ptr<Sprite>> sprites;

	for (uint32_t i = 0; i < 5; ++i) {
		auto newSprite = std::make_unique<Sprite>();

		if (i % 2 == 0) {
			newSprite->Initialize(&spriteRenderer, "resources/uvChecker.png");
		} else {
			newSprite->Initialize(&spriteRenderer, "resources/monsterBall.png");
		}

		newSprite->SetPosition({100.0f + 150.0f * static_cast<float>(i), 100.0f});

		newSprite->SetSize({100.0f, 100.0f});

		sprites.push_back(std::move(newSprite));
	}


	#ifdef USE_IMGUI

	// Particleの一時停止フラグ
	bool isParticlePause = false;

	// ビルボードの有効化
	bool useBillboard = true;

	#endif // USE_IMGUI


	// デバッグ表示用のMaterial Resource
	Microsoft::WRL::ComPtr<ID3D12Resource> emitterWireMaterialResource = CreateBufferResource(device, sizeof(Material));

	Material *emitterWireMaterialData = nullptr;

	hr = emitterWireMaterialResource->Map(0, nullptr, reinterpret_cast<void **>(&emitterWireMaterialData));

	assert(SUCCEEDED(hr));

	// ワイヤーフレームの色
	emitterWireMaterialData->color = {1.0f, 0.7f, 0.1f, 1.0f};

	// ライティングなし
	emitterWireMaterialData->lightingType = LIGHTING_NONE;

	// UV変換なし
	emitterWireMaterialData->uvTransform = Matrix4x4::MakeIdentity4x4();

	// Emitterの範囲表示
	bool showEmitterBounds = true;


	// ライティング方式
	int lightingType = LIGHTING_HALF_LAMBERT;

	const char *lightingTypeItems[] = {
		"None",
		"Lambert",
		"Half Lambert",
	};

	std::unique_ptr<DebugCamera> debugCamera = std::make_unique<DebugCamera>();

	#ifdef USE_IMGUI

	// ImGuiで選択中のモデル
	int32_t selectedModelIndex = 0;

	#endif

	// 生成済みオブジェクト一覧
	std::vector<std::unique_ptr<Object3D>> objectInstances;

	auto createObject = [&](const Model *model, const Vector3 &position) {
		auto object = std::make_unique<Object3D>();

		object->Initialize(&object3DRenderer);
		object->SetModel(model);
		object->SetTranslate(position);

		objectInstances.push_back(std::move(object));
	};

	// ImGuiで設定するパーティクルの更新速度
	float imguiDeltaTime = 1.0f / 60.0f;

	// パーティクルの更新速度
	float deltaTime = imguiDeltaTime;

	// ===========================================================
	// メインループ
	// ===========================================================

	while (true) {

		// windowsのメッセージ処理
		// falseならゲームループを抜ける
		if (!window->ProcessMessage()) {
			break;
		}


		// 入力更新
		Input::GetInstance()->Update();


		// ===========================================================
		// ImGuiの準備
		// ===========================================================

		#ifdef USE_IMGUI

		ImGui_ImplDX12_NewFrame();
		ImGui_ImplWin32_NewFrame();
		ImGui::NewFrame();

		#endif // USE_IMGUI

		// ===========================================================
		// ここからゲームの処理
		// ===========================================================


		//
		// 更新処理
		//

		// 数字の0キーが押されていたら出力ウィンドウに「Press 0」と表示
		if (Input::GetInstance()->IsPressKey(DIK_0)) {
			OutputDebugStringA("Press 0\n");
		}

		// 数字の0キーを押した瞬間なら出力ウィンドウに「Trigger 0」と表示
		if (Input::GetInstance()->IsTriggerKey(DIK_0)) {
			OutputDebugStringA("Trigger 0\n");
		}

		// 数字の0キーを離した瞬間なら出力ウィンドウに「Release 0」と表示
		if (Input::GetInstance()->IsReleaseTriggerKey(DIK_0)) {
			OutputDebugStringA("Release 0\n");
		}

		// Spaceキーを押した瞬間なら音声を再生
		if (Input::GetInstance()->IsTriggerKey(DIK_SPACE)) {
			SoundPlayWave(xAudio2.Get(), soundData1);
		}

		// GamePadのAボタンを押した瞬間なら音声を再生
		if (Input::GetInstance()->IsTriggerGamePadButton(XINPUT_GAMEPAD_A)) {
			SoundPlayWave(xAudio2.Get(), soundData1);
		}

		#ifdef USE_IMGUI


		ImGui::Begin("Texture Color");
		// サウンドのキー説明
		ImGui::Text("Press SPACE key : Play Sound");

		// ゲームパッドのキー説明
		ImGui::SeparatorText("GamePad");
		ImGui::Text("GamePad : %s", Input::GetInstance()->IsGamePadConnected() ? "Connected" : "Not Connected");
		ImGui::Text("Left Stick : Pivot Rotate Camera");
		ImGui::Text("LT / RT : Move Camera Z");
		ImGui::Text("D-Pad : Move Camera XY");


		if (ImGui::TreeNode("Sprite")) {
			Vector2 position = sprite.GetPosition();
			Vector2 size = sprite.GetSize();
			float rotation = sprite.GetRotation();
			Vector4 color = sprite.GetColor();
			Vector2 anchorPoint = sprite.GetAnchorPoint();
			Vector2 textureLeftTop = sprite.GetTextureLeftTop();
			Vector2 textureSize = sprite.GetTextureSize();
			bool isFlipX = sprite.GetFlipX();
			bool isFlipY = sprite.GetFlipY();

			ImGui::DragFloat2("Position", &position.x, 1.0f);
			ImGui::DragFloat2("Size", &size.x, 1.0f);
			ImGui::SliderAngle("Rotation", &rotation);
			ImGui::ColorEdit4("Color", &color.x);
			ImGui::SliderFloat2("Anchor Point", &anchorPoint.x, 0.0f, 1.0f);
			ImGui::DragFloat2("Texture Left Top", &textureLeftTop.x, 1.0f);
			ImGui::DragFloat2("Texture Size", &textureSize.x, 1.0f);
			ImGui::Checkbox("Flip X", &isFlipX);
			ImGui::Checkbox("Flip Y", &isFlipY);


			sprite.SetPosition(position);
			sprite.SetSize(size);
			sprite.SetRotation(rotation);
			sprite.SetColor(color);
			sprite.SetAnchorPoint(anchorPoint);
			sprite.SetFlipX(isFlipX);
			sprite.SetFlipY(isFlipY);
			sprite.SetTextureLeftTop(textureLeftTop);
			sprite.SetTextureSize(textureSize);

			if (ImGui::TreeNode("UVTransform")) {
				ImGui::DragFloat2("UV Translate", &uvTransformSprite.translate.x, 0.01f);
				ImGui::DragFloat2("UV Scale", &uvTransformSprite.scale.x, 0.01f);
				ImGui::SliderAngle("UV Rotate", &uvTransformSprite.rotate.z);

				sprite.SetUVTransform(Matrix4x4::MakeAffineMatrix(uvTransformSprite));

				ImGui::TreePop();
			}

			ImGui::TreePop();
		}


		// パーティクル周りの設定
		ImGui::SeparatorText("Particle");

		// 初期化
		if (ImGui::Button("ParticleInitialize")) {
			particleSystem.Initialize();
		}

		// 一時停止
		ImGui::Checkbox("Particle Pause", &isParticlePause);

		// パーティクルの実行速度
		ImGui::DragFloat("Particle Execution speed", &imguiDeltaTime, 0.001f, 0.0f, 1.0f / 60.0f);

		if (isParticlePause) {
			deltaTime = 0.0f;
		} else {
			deltaTime = imguiDeltaTime;
		}

		// ビルボードの有効化
		ImGui::Checkbox("Use Billboard", &useBillboard);
		particleSystem.SetBillboardEnabled(useBillboard);


		ImGui::SeparatorText("Emitter Create");

		// Emitterを追加
		if (ImGui::Button("Create Emitter")) {
			Vector3 position{static_cast<float>(emitterInstances.size()) * 2.0f, 0.0f, 0.0f};

			emitterInstances.push_back(CreateEmitterInstance(device, position));
		}

		ImGui::Checkbox("Show Emitter Bounds", &showEmitterBounds);

		ImGui::SeparatorText("Emitter List");

		for (int32_t emitterIndex = 0; emitterIndex < static_cast<int32_t>(emitterInstances.size()); ++emitterIndex) {

			EmitterInstance &instance = emitterInstances[emitterIndex];
			ParticleEmitter &emitter = instance.emitter;

			ImGui::PushID(emitterIndex);

			bool shouldDelete = false;

			std::string label = std::format("Emitter {}", emitterIndex);

			if (ImGui::TreeNode(label.c_str())) {

				// 即時発生
				if (ImGui::Button("Add Particle")) {
					emitter.Emit(particleSystem);
				}

				// 有効・無効
				bool enabled = emitter.IsEnabled();

				if (ImGui::Checkbox("Enable Emitter", &enabled)) {
					emitter.SetEnabled(enabled);
				}

				// 位置
				Vector3 position = emitter.GetTransform().translate;

				if (ImGui::DragFloat3("Position", &position.x, 0.05f)) {
					emitter.SetPosition(position);
				}

				// 発生数
				int count = static_cast<int>(emitter.GetCount());

				if (ImGui::SliderInt("Emit Count", &count, 0, 100)) {
					emitter.SetCount(static_cast<uint32_t>(count));
				}

				// 発生頻度
				float frequency = emitter.GetFrequency();

				if (ImGui::DragFloat("Emit Frequency", &frequency, 0.01f, 0.0f, 10.0f)) {
					emitter.SetFrequency(frequency);
				}

				// 発生設定
				ParticleSpawnSettings &settings = emitter.GetSpawnSettings();

				ImGui::SeparatorText("Spawn Settings");

				// 発生位置のランダム幅
				ImGui::DragFloat3("Position Range", &settings.positionRange.x, 0.05f, 0.0f, 100.0f);

				// 初速度
				ImGui::DragFloat3("Base Velocity", &settings.baseVelocity.x, 0.05f, -100.0f, 100.0f);

				// 速度のランダム幅
				ImGui::DragFloat3("Velocity Range", &settings.velocityRange.x, 0.05f, 0.0f, 100.0f);

				// 基準色
				ImGui::ColorEdit4("Base Color", &settings.baseColor.x);

				// 色のランダム幅
				ImGui::DragFloat3("Color Range", &settings.colorRange.x, 0.01f, 0.0f, 1.0f);

				// 寿命
				ImGui::DragFloat("Min Lifetime", &settings.minLifetime, 0.05f, 0.01f, 30.0f);

				// 最大寿命
				ImGui::DragFloat("Max Lifetime", &settings.maxLifetime, 0.05f, 0.01f, 30.0f);

				// 最小寿命が最大寿命を超えないようにする
				if (settings.minLifetime > settings.maxLifetime) {
					settings.maxLifetime = settings.minLifetime;
				}

				// エミッターの削除
				if (ImGui::Button("Delete Emitter")) {
					shouldDelete = true;
				}

				ImGui::TreePop();
			}

			ImGui::PopID();

			if (shouldDelete) {
				// GPUがリソースを使い終わってから破棄する
				directXCore->WaitForGPU();

				emitterInstances.erase(emitterInstances.begin() + emitterIndex);

				break;
			}
		}


		ImGui::SeparatorText("Model Create");

		const auto &models = modelManager.GetModels();

		std::vector<const char *> modelNames;

		// モデル名一覧の生成
		for (const auto &model : models) {
			modelNames.push_back(model->GetName().c_str());
		}

		if (!models.empty()) {

			if (selectedModelIndex < 0 || selectedModelIndex >= static_cast<int32_t>(models.size())) {
				selectedModelIndex = 0;
			}

			ImGui::Combo("Create Model", &selectedModelIndex, modelNames.data(), static_cast<int32_t>(modelNames.size()));

			if (ImGui::Button("Create")) {
				createObject(models[selectedModelIndex].get(), {static_cast<float>(objectInstances.size()) * 1.5f, 0.0f, 0.0f});
			}
		}

		ImGui::SeparatorText("Object List");

		for (int32_t objectIndex = 0; objectIndex < static_cast<int32_t>(objectInstances.size()); ++objectIndex) {

			Object3D &object = *objectInstances[objectIndex];

			ImGui::PushID(objectIndex);

			// モデル名の取得
			std::string modelName = "No Model";

			if (object.GetModel() != nullptr) {
				modelName = object.GetModel()->GetName();
			}

			std::string treeLabel = std::format("Object {} : {}###ObjectTree", objectIndex, modelName);

			bool shouldDelete = false;

			if (ImGui::TreeNode(treeLabel.c_str())) {

				// 使用中のモデルの検索
				int32_t currentModelIndex = -1;

				for (int32_t i = 0; i < static_cast<int32_t>(models.size()); ++i) {

					if (models[i].get() == object.GetModel()) {
						currentModelIndex = i;
						break;
					}
				}

				// モデルの切り替え
				if (!models.empty()) {
					if (ImGui::Combo("Model", &currentModelIndex, modelNames.data(),
					                 static_cast<int32_t>(modelNames.size()))) {
						object.SetModel(models[currentModelIndex].get());
					}
				}

				// マテリアル
				ImGui::ColorEdit4("Color", &object.GetColor().x);

				ImGui::Combo("Lighting Type", &object.GetLightingType(), lightingTypeItems,
				             _countof(lightingTypeItems));

				const char *blendModeItems[] = {"None", "Normal", "Add", "Subtract", "Multiply", "Screen"};

				ImGui::Combo("Blend Mode", &object.GetBlendMode(), blendModeItems, _countof(blendModeItems));

				// Transform
				Transform &transform = object.GetTransform();

				ImGui::DragFloat3("Translate", &transform.translate.x, 0.01f);

				ImGui::DragFloat3("Rotate", &transform.rotate.x, 0.01f);

				ImGui::DragFloat3("Scale", &transform.scale.x, 0.01f);

				// UV変換
				if (ImGui::TreeNode("UVTransform")) {

					Transform &uvTransform = object.GetUVTransform();

					ImGui::DragFloat2("UV Translate", &uvTransform.translate.x, 0.01f, -10.0f, 10.0f);

					ImGui::DragFloat2("UV Scale", &uvTransform.scale.x, 0.01f, -10.0f, 10.0f);

					ImGui::SliderAngle("UV Rotate", &uvTransform.rotate.z);

					ImGui::TreePop();
				}

				// オブジェクトの削除
				if (ImGui::Button("Delete")) {
					shouldDelete = true;
				}

				ImGui::TreePop();
			}

			ImGui::PopID();

			if (shouldDelete) {
				objectInstances.erase(objectInstances.begin() + objectIndex);
				break;
			}
		}

		ImGui::Combo("Lighting Type", &lightingType, lightingTypeItems, _countof(lightingTypeItems));

		ImGui::ColorEdit4("Light Color", &directionalLightData->color.x);
		ImGui::DragFloat3("Light Direction", &directionalLightData->direction.x, 0.01f);
		ImGui::DragFloat("Light Intensity", &directionalLightData->intensity, 0.01f);

		ImGui::End();

		#endif // USE_IMGUI

		// ライティングタイプの適用
		materialData->lightingType = lightingType;


		debugCamera->Update();

		// 3Dオブジェクトの更新
		for (const auto &object : objectInstances) {
			object->Update(debugCamera->GetViewProjectionMatrix());
		}

		// すべてのEmitterを更新
		for (EmitterInstance &instance : emitterInstances) {
			instance.emitter.Update(deltaTime, particleSystem);
		}

		// カメラの回転行列を取得
		const Matrix4x4 &cameraMatrix = debugCamera->GetCameraRotationMatrix();

		// パーティクルの更新
		particleSystem.Update(deltaTime, debugCamera->GetViewProjectionMatrix(), cameraMatrix, instancingData);

		// すべてのEmitterのワイヤーフレームを更新
		for (EmitterInstance &instance : emitterInstances) {

			// Emitterの生成設定
			const ParticleSpawnSettings &settings = instance.emitter.GetSpawnSettings();

			// EmitterのTransform
			const Transform &emitterTransform = instance.emitter.GetTransform();

			// ワイヤーフレームのTransform
			Transform wireTransform{};

			// 生成範囲をScaleに反映
			wireTransform.scale = settings.positionRange;

			// 現在はAABBなので回転なし
			wireTransform.rotate = {0.0f, 0.0f, 0.0f};

			// Emitterの位置を中心にする
			wireTransform.translate = emitterTransform.translate;

			// World行列
			Matrix4x4 worldMatrix = Matrix4x4::MakeAffineMatrix(wireTransform);

			// WVP行列
			Matrix4x4 wvpMatrix = Matrix4x4::Multiply(worldMatrix, debugCamera->GetViewProjectionMatrix());

			// EmitterごとのGPUリソースへ書き込む
			instance.wvpData->world = worldMatrix;
			instance.wvpData->WVP = wvpMatrix;
		}


		// スプライトの更新
		sprite.Update();

		for (const auto &spriteInstance : sprites) {
			spriteInstance->Update();
		}

		// Lightの方向は正規化しておく
		directionalLightData->direction = Vector3::Normalize(directionalLightData->direction);


		#ifdef USE_IMGUI

		// ImGuiの内部コマンドを生成する
		ImGui::Render();

		#endif // USE_IMGUI


		//
		// 更新処理終了
		//



		// ===========================================================
		// ここまでゲームの処理
		// ===========================================================


		// 描画前処理
		directXCore->PreDraw();

		// 3Dオブジェクト共通描画設定
		object3DRenderer.PreDraw(directionalLightResource->GetGPUVirtualAddress());

		// 3Dオブジェクトの描画
		for (const auto &object : objectInstances) {
			object->Draw();
		}


		// Particleの描画処理
		particleSystem.Draw(particleDrawContext);


		// ===========================================================
		// Emitterの範囲をワイヤーフレームで描画
		// ===========================================================

		// Emitterの範囲をワイヤーフレームで描画
		if (showEmitterBounds && !emitterInstances.empty()) {

			// ワイヤーフレーム共通描画設定
			object3DRenderer.PreDrawWireframe(directionalLightResource->GetGPUVirtualAddress());

			// 頂点バッファの設定
			commandList->IASetVertexBuffers(0, 1, &emitterWireMeshResource.vertexBufferView);

			// マテリアルの設定
			commandList->SetGraphicsRootConstantBufferView(0, emitterWireMaterialResource->GetGPUVirtualAddress());

			// テクスチャの設定
			commandList->SetGraphicsRootDescriptorTable(2, white1x1TextureSrvHandleGPU);

			// Emitterごとに異なるWVPで描画
			for (const EmitterInstance &instance : emitterInstances) {

				commandList->SetGraphicsRootConstantBufferView(1, instance.wvpResource->GetGPUVirtualAddress());

				commandList->DrawInstanced(static_cast<UINT>(emitterWireMeshResource.vertices.size()), 1, 0, 0);
			}
		}


		// スプライト共通描画設定
		spriteRenderer.PreDraw(directionalLightResource->GetGPUVirtualAddress());

		// スプライトの描画
		sprite.Draw();

		for (const auto &newSprite : sprites) {
			newSprite->Draw();
		}


		#ifdef USE_IMGUI

		// 実際のcommandListのImGuiの描画コマンドを積む
		ImGui_ImplDX12_RenderDrawData(ImGui::GetDrawData(), commandList.Get());

		#endif // USE_IMGUI


		// 描画後処理
		directXCore->PostDraw();
	}

	#ifdef USE_IMGUI

	// ImGuiの終了処理
	ImGui_ImplDX12_Shutdown();
	ImGui_ImplWin32_Shutdown();
	ImGui::DestroyContext();

	#endif // USE_IMGUI

	// XAudio2解放
	xAudio2.Reset();

	// 音声データ解放
	SoundUnload(&soundData1);

	// GPUの処理完了待機
	directXCore->WaitForGPU();

	// 3Dオブジェクトの解放
	objectInstances.clear();

	// モデルマネージャーの終了
	modelManager.Finalize();

	// スプライトの解放
	sprites.clear();

	// テクスチャマネージャーの終了
	textureManager.Finalize();

	Log(log, ConvertString(std::format(L"\nlog\n")));

	window->Finalize();

	CoUninitialize();

	return 0;
}