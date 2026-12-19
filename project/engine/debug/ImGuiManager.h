#pragma once

#ifdef USE_IMGUI

#include "imgui.h"
#include "imgui_impl_dx12.h"
#include "imgui_impl_win32.h"

#endif

// 前方宣言
class Window;
class DirectXCore;
class SrvManager;

// ImGui管理クラス
class ImGuiManager {
  public:
	// 初期化
	void Initialize(Window *window, DirectXCore *directXCore, SrvManager *srvManager);

	// 終了処理
	void Finalize();

	// ImGui受付開始
	void Begin();

	// ImGui受付終了
	void End();

	// 描画
	void Draw();

	ImGuiManager() = default;
	~ImGuiManager() = default;

	// コピー禁止
	ImGuiManager(const ImGuiManager &) = delete;
	ImGuiManager &operator=(const ImGuiManager &) = delete;

  private:
	// DirectX共通処理
	DirectXCore *directXCore_ = nullptr;

	// SRV管理
	SrvManager *srvManager_ = nullptr;
};