// the creation of a content which is no imported asset
#include "SceneContent.h"

SceneContentAsset::SceneContentAsset(std::vector<std::byte> data_)
	:
	library(nullptr),
	id(),
	data(std::move(data_)),
	content(data)
{

}

std::unique_ptr<SceneCreation> SceneCreation::FromContent(Scene& scene, std::shared_ptr<SceneContentAsset> content, const SceneLoadContext& context)
{
	return std::unique_ptr<SceneCreation>(new SceneCreation(std::move(content), scene, context));
}
