#pragma once
#include "Includes/CppIncludes.h"
#include "Includes/DirectXIncludes.h"

// which scene indices have a world transform that mirrors, such as a negative scale on one axis. Their triangles
// are wound the other way round, so they are drawn with a pipeline state of their own. No GPU, so it is covered by tests
class MirroredObjects
{
public:
	// makes room for the scene indices below count
	void Reserve(size_t count);

	// whenever the transform of a reserved index is written
	void Set(unsigned int sceneIndex, const DirectX::XMMATRIX& transform);

	// the index is free
	void Release(unsigned int sceneIndex);

	// not 0 for mirrored scene indices, nullptr while there are none
	const std::uint8_t* GetFlags() const;

private:
	void SetFlag(unsigned int sceneIndex, bool isMirrored);

private:
	std::vector<std::uint8_t> m_flags;
	size_t m_mirroredCount = 0;
};

// instances of both windings can't share a draw. Calls 'addDraw(isMirrored, accepts)' for each winding which may be drawn,
// where 'accepts' takes the instances of 'isDrawn' with this winding. 'mirrored' are the flags of MirroredObjects
template<class Filter, class AddDraw>
void ForEachWinding(const std::uint8_t* mirrored, const Filter& isDrawn, const AddDraw& addDraw)
{
	if (mirrored == nullptr)
	{
		addDraw(false, isDrawn);
		return;
	}

	for (const bool isMirrored : { false, true })
		addDraw(isMirrored, [&](const auto& instance)
			{
				return isDrawn(instance) && (mirrored[instance.sceneIndex] != 0) == isMirrored;
			});
}
