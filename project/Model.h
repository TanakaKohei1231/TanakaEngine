#pragma once
#include "ModelData.h"

// 前方宣言
class DirectXCore;

class Model {
  public:

	void Initialize(
		DirectXCore *directXCore,
		const std::string &name,
		const ModelData &modelData,
		const std::vector<std::string> &texturePaths = {}
	);

	void Draw(ID3D12GraphicsCommandList *commandList) const;

	// モデル名の取得
	const std::string &GetName() const { return name_; }

  private:
	// モデル名
	std::string name_;

	// メッシュ一覧
	std::vector<MeshResource> meshes_;

	// マテリアル一覧
	std::vector<ModelMaterialResource> materials_;
};