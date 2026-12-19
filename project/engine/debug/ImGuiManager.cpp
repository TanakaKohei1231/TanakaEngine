#include "ImGuiManager.h"
#include "engine/graphics/DirectXCore.h"
#include "engine/graphics/SrvManager.h"
#include "engine/platform/Window.h"
#include <stdexcept>

void ImGuiManager::Initialize([[maybe_unused]] Window *window, [[maybe_unused]] DirectXCore *directXCore, [[maybe_unused]] SrvManager *srvManager) {

#ifdef USE_IMGUI

	// 各クラスを参照
	directXCore_ = directXCore;
	srvManager_ = srvManager;

	// ImGuiのコンテキスト生成
	IMGUI_CHECKVERSION();
	ImGui::CreateContext();

	// スタイル設定
	ImGui::StyleColorsDark();

	// Win32用初期化
	if (!ImGui_ImplWin32_Init(window->GetHwnd())) {
		ImGui::DestroyContext();
		throw std::runtime_error("ImGui Win32 initialization failed");
	}

	// DirectX12用初期化情報
	ImGui_ImplDX12_InitInfo initInfo{};

	initInfo.Device = directXCore_->GetDevice().Get();
	initInfo.CommandQueue = directXCore_->GetCommandQueue().Get();
	initInfo.NumFramesInFlight = static_cast<int>(directXCore_->GetSwapChainResourcesNum());

	initInfo.RTVFormat = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
	initInfo.DSVFormat = DXGI_FORMAT_D24_UNORM_S8_UINT;

	// SRV用ディスクリプタヒープ
	initInfo.SrvDescriptorHeap = srvManager_->GetDescriptorHeap().Get();

	// コールバックから参照するデータ
	initInfo.UserData = srvManager_;

	// SRV確保用コールバック
	initInfo.SrvDescriptorAllocFn = [](ImGui_ImplDX12_InitInfo *info, D3D12_CPU_DESCRIPTOR_HANDLE *outCpuHandle, D3D12_GPU_DESCRIPTOR_HANDLE *outGpuHandle) {
		SrvManager *srvManager = static_cast<SrvManager *>(info->UserData);

		// SRVインデックスを確保
		uint32_t srvIndex = srvManager->Allocate();

		// CPU・GPUハンドルを取得
		*outCpuHandle = srvManager->GetCPUDescriptorHandle(srvIndex);

		*outGpuHandle = srvManager->GetGPUDescriptorHandle(srvIndex);
	};

	// SRV解放用コールバック
	initInfo.SrvDescriptorFreeFn = [](ImGui_ImplDX12_InitInfo *, D3D12_CPU_DESCRIPTOR_HANDLE, D3D12_GPU_DESCRIPTOR_HANDLE) {
		// 現時点ではSrvManagerに解放機能がないため何もしない
	};

	// DirectX12用ImGuiの初期化
	if (!ImGui_ImplDX12_Init(&initInfo)) {
		ImGui_ImplWin32_Shutdown();
		ImGui::DestroyContext();
		throw std::runtime_error("ImGui DX12 initialization failed");
	}

#endif
}

void ImGuiManager::Finalize() {

#ifdef USE_IMGUI

	// ImGuiの終了処理
	ImGui_ImplDX12_Shutdown();
	ImGui_ImplWin32_Shutdown();
	ImGui::DestroyContext();

#endif
}

void ImGuiManager::Begin() {

#ifdef USE_IMGUI

	// ImGuiフレーム開始
	ImGui_ImplDX12_NewFrame();
	ImGui_ImplWin32_NewFrame();
	ImGui::NewFrame();

#endif
}

void ImGuiManager::End() {

#ifdef USE_IMGUI

	// ImGui描画データの生成
	ImGui::Render();

#endif
}

void ImGuiManager::Draw() {

#ifdef USE_IMGUI

	// SRV用ディスクリプタヒープの設定
	srvManager_->PreDraw();

	// ImGuiの描画コマンドを発行
	ImGui_ImplDX12_RenderDrawData(ImGui::GetDrawData(), directXCore_->GetCommandList().Get());

#endif
}