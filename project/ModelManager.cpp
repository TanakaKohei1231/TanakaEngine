#include "ModelManager.h"
#include <cassert>
#include <filesystem>
#include <utility>

ModelManager &ModelManager::GetInstance() {
	static ModelManager instance;
	return instance;
}

void ModelManager::Initialize(DirectXCore *directXCore) {
	assert(directXCore);

	directXCore_ = directXCore;
}

void ModelManager::Finalize() {
	models_.clear();

	directXCore_ = nullptr;
}

const Model *ModelManager::LoadModel(const std::string &filePath, const std::vector<std::string> &texturePaths) {
	// ファイルパスの表記の統一
	std::filesystem::path path = std::filesystem::path(filePath).lexically_normal();

	std::string name = path.generic_string();

	// 読み込み済みモデルの確認
	const Model *existingModel = FindModel(name);

	if (existingModel != nullptr) {
		return existingModel;
	}

	std::string directoryPath = path.parent_path().generic_string();

	if (directoryPath.empty()) {
		directoryPath = ".";
	}

	// OBJファイルの読み込み
	ModelData modelData = LoadObjFile(directoryPath, path.filename().generic_string());

	return CreateModel(name, modelData, texturePaths);
}

const Model *ModelManager::CreateModel(const std::string &name, const ModelData &modelData, const std::vector<std::string> &texturePaths) {
	assert(directXCore_);

	// 登録済みモデルの確認
	const Model *existingModel = FindModel(name);

	if (existingModel != nullptr) {
		return existingModel;
	}

	// モデルの生成
	auto model = std::make_unique<Model>();

	model->Initialize(directXCore_, name, modelData, texturePaths);

	const Model *modelPtr = model.get();

	models_.push_back(std::move(model));

	return modelPtr;
}

const Model *ModelManager::FindModel(const std::string &name) const {
	std::string key = std::filesystem::path(name).lexically_normal().generic_string();

	for (const auto &model : models_) {
		if (model->GetName() == key) {
			return model.get();
		}
	}

	return nullptr;
}