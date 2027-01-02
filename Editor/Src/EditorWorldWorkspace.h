#pragma once
#include "EditorNeighbours.h"
#include "EditorRegions.h"
#include "EditorWorldDocument.h"

#include <functional>
#include <unordered_set>

// everything of the editor about large worlds: the world which is open beside the scene, the map of its regions, what is
// shown around the open region, and what is wrong with it. Without a world it does nothing
class EditorWorldWorkspace
{
	friend class EditorCheck;

public:
	static constexpr const char* mapName = "Map";
	static constexpr int maxRings = 3;

	struct Services
	{
		std::function<void(std::function<void()>)> defer; // to the start of the next frame
		std::function<void(const std::filesystem::path&)> openScene; // asks about unsaved changes first
		std::function<void(DirectX::XMFLOAT3 position, float pitch)> setCamera;
		std::function<void()> importFiles; // of the folder of the world
		std::function<bool()> isImporting;
		std::function<std::filesystem::path()> getContentFolder; // where imports of the world go
	};

	EditorWorldWorkspace(EditorDocument& document, JobSystem& jobs, Services services);

public: // the world
	EditorWorldDocument& GetWorld();
	const EditorWorldDocument& GetWorld() const;

	// false and an issue if it can't
	bool Open(const std::filesystem::path& root, const std::filesystem::path& file);
	bool New(const std::filesystem::path& root, const std::filesystem::path& file);
	bool Save();
	void Close();
	// runs the action, after asking what to do with unsaved changes of the world
	void RequestDiscard(std::function<void()> action);

	// the region whose file is the open scene
	std::optional<WorldRegionCoordinates> GetOpenRegion() const;
	bool IsAsking() const; // a question is open, keys are not for the scene

public: // regions, each change is a step of undo of the world
	void OpenRegion(WorldRegionCoordinates region);
	// with an empty scene
	bool NewRegion(WorldRegionCoordinates region);
	// the scene of another one, as it was saved last, moved to that place
	bool CopyRegion(WorldRegionCoordinates from, WorldRegionCoordinates to);
	// the same, and the old place is free afterwards. The file of it stays
	bool MoveRegion(WorldRegionCoordinates from, WorldRegionCoordinates to);
	void RemoveRegion(WorldRegionCoordinates region);

public: // the open region
	// listed objects which stand outside of it
	const std::vector<EditorRegions::Outside>& GetOutside() const;
	bool IsOutside(std::uint64_t id) const;
	// those of the selected objects which stand in another region go into its file. Asks first, see Draw
	void AskToMove();
	bool MoveSelected();
	const std::vector<EditorRegions::Seam>& GetSeams() const;
	// all edges take the heights of the neighbours
	void TakeSeams();

public: // what is around
	bool showsNeighbours = true;
	int rings = 1; // of regions around the open one
	bool showsMap = true;
	const EditorNeighbours& GetNeighbours() const;

public: // each frame
	void Update();
	// the map, the questions, and the border on the ground
	void Draw();
	// a part of the window of issues
	void DrawIssues();
	// of the View menu
	void DrawViewItems();
	// after a save or an import, so that what has to be imported is looked for again
	void NotifyFilesChanged();

private: // helpers
	void Refresh();
	void LookAtRegion(WorldRegionCoordinates region);
	void DrawBorder();
	void DrawMap();
	void DrawMapCanvas();
	void DrawCellMenu();
	void DrawQuestions();
	void Report(const std::string& problem);

private:
	EditorDocument& m_document;
	EditorWorldDocument m_world;
	EditorNeighbours m_neighbours;
	Services m_services;

	std::optional<WorldRegionCoordinates> m_open;
	std::uint64_t m_loadCount = 0;
	std::uint64_t m_revision = 0; // of the world, for what Update keeps
	std::uint64_t m_documentRevision = 0;
	unsigned int m_frames = 0;
	int m_ringsShown = 0; // of the last frame

	std::vector<EditorRegions::Outside> m_outside;
	std::unordered_set<std::uint64_t> m_outsideIds;
	std::vector<EditorRegions::Seam> m_seams;

	std::vector<std::string> m_unimported;
	bool m_isImportOutdated = true;
	bool m_wasImporting = false;
	bool m_wasModified = false; // of the scene, to tell a save

	// the map: pixels of one region, and where the middle of the window looks, in regions
	float m_zoom = 72.0f;
	DirectX::XMFLOAT2 m_view = { 0.5f, 0.5f };
	bool m_isViewSet = false;
	std::optional<WorldRegionCoordinates> m_cell; // of the menu
	std::optional<WorldRegionCoordinates> m_dragged;

	std::optional<WorldRegionCoordinates> m_removed; // asked about
	std::string m_moveQuestion;
	std::function<void()> m_pending; // waits for the answer about unsaved changes of the world
};
