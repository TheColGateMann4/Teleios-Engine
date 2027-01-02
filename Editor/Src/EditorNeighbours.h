#pragma once
#include "EditorDocument.h"
#include "Scene/AssetPreparation.h"
#include "Scene/Scene.h"
#include "Scene/SceneContent.h"
#include "Scene/WorldStreaming.h"

#include <filesystem>
#include <unordered_set>

class JobSystem;

// what is shown beside the open scene and is never a part of it: the neighbour regions of a world as their files were
// saved last, and a sun for a region without one. All of it has UnsavedComponent, so that it is not listed, picked or
// saved, takes neither ids nor name numbers of the scene, and brings only what is seen: no lights and cameras, which
// would count for the limits of the scene, and no bodies, sounds, particles or endpoints. It draws nothing itself
class EditorNeighbours
{
public:
	struct Region
	{
		WorldRegionCoordinates place;
		std::filesystem::path scene;
	};

	// jobs prepare the assets of a region before it is created, nullptr: on the calling thread
	EditorNeighbours(EditorDocument& document, JobSystem* jobs);
	~EditorNeighbours() = default; // call Clear before, what is half made is taken back otherwise

	EditorNeighbours(const EditorNeighbours&) = delete;
	EditorNeighbours& operator=(const EditorNeighbours&) = delete;

public:
	// what to show, the nearest first. Others go away with the next Update
	void SetRegions(std::vector<Region> regions);

	// a sun of the editor while the scene has no light of a direction of its own
	void SetSun(bool isWanted);

	// once a frame, before the scene is updated. Creates entities for about the time
	void Update(double milliseconds = 1.5);

	// looks at the files now, not only every few calls of Update
	void CheckFiles();

	// removes everything at once. The next Update begins again
	void Clear();

public: // queries
	bool IsBusy() const;
	bool IsShown(WorldRegionCoordinates place) const;
	std::vector<Entity> GetEntities(WorldRegionCoordinates place) const; // those which are there
	std::string GetProblem(WorldRegionCoordinates place) const; // why it isn't shown, empty otherwise
	size_t GetShownCount() const;

private:
	struct Slot
	{
		enum class State
		{
			Waiting,
			Preparing,
			Creating,
			Shown,
			Failed
		};

		Region region;
		State state = State::Waiting;
		std::filesystem::file_time_type time;
		// the content has to outlive the preparation and the creation
		std::shared_ptr<SceneContentAsset> content;
		AssetPreparation preparation;
		std::unique_ptr<SceneCreation> creation;
		std::vector<Entity> entities;
		std::unordered_set<Entity> seen; // which were made into ones of a neighbour
		std::vector<std::string> materials; // which it brought
		std::string problem;
	};

	// ids and name numbers of the scene stay as they were, what is made meanwhile counts on its own
	class Numbering
	{
	public:
		Numbering(Scene& scene, std::uint64_t& next);
		~Numbering();
		Numbering(const Numbering&) = delete;
		Numbering& operator=(const Numbering&) = delete;

	private:
		Scene& m_scene;
		std::uint64_t& m_next;
		SceneNumbering m_numbering;
	};

private: // helpers
	SceneLoadContext MakeContext() const;
	void Start(Slot& slot);
	void Create(Slot& slot);
	// what is new of a creation, before the scene sees it
	void Take(Slot& slot);
	void Remove(Slot& slot);
	void Fail(Slot& slot, std::string problem);
	void UpdateSun();
	const Slot* Find(WorldRegionCoordinates place) const;

private:
	EditorDocument& m_document;
	JobSystem* m_pJobs = nullptr;
	std::vector<Slot> m_slots;
	std::vector<std::string> m_released; // materials to release once their entities are gone

	Entity m_sun;
	bool m_isSunWanted = false;
	double m_milliseconds = 0.0;
	unsigned int m_calls = 0;
	std::uint64_t m_nextId = std::uint64_t(1) << 60; // far from those of any scene
};
