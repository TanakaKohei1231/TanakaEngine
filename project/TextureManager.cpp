#include "TextureManager.h"

TextureManager &TextureManager::GetInstance() {
	static TextureManager instance;
	return instance;
}

void TextureManager::Initialize() {}

void TextureManager::Finalize() {}

void TextureManager::LoadTexture(const std::string &filePath) {}
