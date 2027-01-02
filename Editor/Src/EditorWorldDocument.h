#pragma once
#include "Includes/CppIncludes.h"
#include "Scene/WorldDescription.h"
#include "Scene/WorldStreaming.h"

#include <filesystem>
#include <map>

// the world which is edited: the .data file with its description, where the scenes of the regions are, and the undo of
// its own changes. Scenes are assets of the project and stay in its list, also once no region names them.
// It draws nothing and touches no scene
class EditorWorldDocument
{
public:
	// what errors of the last call which returned false say
	const std::string& GetError() const;

public: // files
	// an empty world into a new file below the folder of the project, which is added to its asset list
	bool New(const std::filesystem::path& root, const std::filesystem::path& file, float regionSize, DirectX::XMFLOAT2 origin);
	bool Open(const std::filesystem::path& root, const std::filesystem::path& file);
	// the description of a copy as unsaved work on 'file', such as one of an autosave
	bool Restore(const std::filesystem::path& root, const std::filesystem::path& copy, const std::filesystem::path& file);
	// writes a temporary file first and then replaces
	bool Save();
	void Close();

	bool IsOpen() const;
	bool IsModified() const;
	const std::filesystem::path& GetPath() const;
	const std::filesystem::path& GetRoot() const;
	std::string GetName() const; // of the file, without extension
	const WorldDescription& GetDescription() const;

	// grows with every change, also of undo, and with each file which is opened
	std::uint64_t GetRevision() const;

public: // regions
	const WorldRegionDescription* FindRegion(WorldRegionCoordinates region) const;
	// empty if the asset list has no asset with the id of the region
	std::filesystem::path GetScenePath(WorldRegionCoordinates region) const;
	// no region, or no file to open
	bool IsMissing(WorldRegionCoordinates region) const;
	std::optional<WorldRegionCoordinates> FindRegionOfScene(const std::filesystem::path& scene) const;
	// a file of a new region which is not there yet: <folder of the world>/<name of the world>/Region_<x>_<z>.scene
	std::filesystem::path MakeScenePath(WorldRegionCoordinates region) const;

public: // changes, each one a step of undo. Files of scenes are written by the caller and stay, whatever is undone
	// the size of regions and the origin only while there are none: scenes hold world positions
	bool SetRegionSize(float size);
	bool SetOrigin(DirectX::XMFLOAT2 origin);
	// the scene is added to the asset list of the project at once
	bool AddRegion(WorldRegionCoordinates region, const std::filesystem::path& scene);
	bool RemoveRegion(WorldRegionCoordinates region);
	// to a free place, with the scene which holds what was moved there
	bool MoveRegion(WorldRegionCoordinates from, WorldRegionCoordinates to, const std::filesystem::path& scene);

	bool CanUndo() const;
	bool CanRedo() const;
	bool Undo();
	bool Redo();

public:
	// files of the world which are not imported into the content folder as they are on disk, as paths from the root
	std::vector<std::string> FindUnimported(const std::filesystem::path& contentFolder) const;

private:
	bool Fail(std::string error);
	// checks it and keeps the one before for undo
	bool Change(WorldDescription description);
	// adds the file to the asset list if it is not in it, returns its id. 0 and an error if it can't
	std::uint64_t Register(const std::filesystem::path& file, bool isScene);
	// reads the asset list again
	void ReadAssetList();

private:
	std::filesystem::path m_root;
	std::filesystem::path m_path;
	WorldDescription m_description;
	std::map<std::uint64_t, std::string> m_scenes; // paths from the root of the scenes of the asset list, by id

	std::vector<WorldDescription> m_undo;
	std::vector<WorldDescription> m_redo;
	std::vector<std::byte> m_saved; // content of the file

	std::uint64_t m_revision = 0;
	std::string m_error;
};
