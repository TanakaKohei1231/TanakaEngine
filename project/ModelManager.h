#pragma once
#include "Model.h"
#include <memory>
#include <string>
#include <vector>

// 前方宣言
class DirectXCore;

class ModelManager {
  public:
	static ModelManager &GetInstance();

	void Initialize(DirectXCore *directXCore);
	void Finalize();

	const Model *LoadModel(const std::string &filePath, const std::vector<std::string> &texturePaths = {});

	// 生成済みモデルデータの登録
	const Model *CreateModel(const std::string &name, const ModelData &modelData, const std::vector<std::string> &texturePaths = {});

	// モデルの検索
	const Model *FindModel(const std::string &name) const;

	// モデル一覧の取得
	const std::vector<std::unique_ptr<Model>> &GetModels() const { return models_; }

  private:
	DirectXCore *directXCore_ = nullptr;

	// 読み込み済みモデル一覧
	std::vector<std::unique_ptr<Model>> models_;

	// シングルトンにする
	ModelManager() = default;
	~ModelManager() = default;
	ModelManager(const ModelManager &) = delete;
	ModelManager &operator=(const ModelManager &) = delete;
};