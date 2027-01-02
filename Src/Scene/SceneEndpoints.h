#pragma once
#include "Includes/CppIncludes.h"
#include "Physics/PhysicsWorld.h"
#include "Scene/Components/EndpointComponent.h"
#include "System/EventHub.h"
#include "Ui/UiElement.h"

#include <filesystem>
#include <map>
#include <optional>
#include <set>

class AssetLibrary;
class Scene;

// where the file of a document of a scene is, in UTF-8, empty if there is none
using UiDocumentFinder = std::function<std::string(const std::string& document)>;

// all that a scene file offers, without running it
struct SceneFileEndpoints
{
	std::vector<EndpointDeclaration> endpoints; // as EventHub::GetEndpoints gives them
	std::vector<std::string> issues; // of loading, and documents which are not found
};

// connects the endpoints of a scene (EndpointComponent) with a hub: declares them and emits the events of physics.
// Those of its UI documents (UiDocumentComponent) are declared from their files, also before they are loaded and
// without an interface. The applications have one. Events and component values reach listeners, no code of the game is in a file
class SceneEndpoints : private PhysicsEventObserver
{
public:
	// both have to outlive it
	SceneEndpoints(EventHub& events, Scene& scene);
	SceneEndpoints(const SceneEndpoints&) = delete;
	SceneEndpoints& operator=(const SceneEndpoints&) = delete;

public:
	// before each physics step, so that a replaced world is connected too. Bodies of entities with contact endpoints are
	// made to report contacts. The handlers of the game stay. It has to outlive the updates of the world
	void ConnectPhysics(PhysicsWorld& world);

	// emits the enabled endpoints of one kind of an entity, such as its Custom ones
	void Emit(Entity entity, EndpointKind kind, Entity other = {});

public: // documents
	// Application asks its interface, which has added folders. By default FindDocument
	void SetDocumentFinder(UiDocumentFinder finder);

	// looked up below the asset root, then in the "Ui" folder of the engine beside the executable
	static std::string FindDocument(const std::string& document);
	// of the text of a file, without loading it. Nothing if it can't be read
	static std::optional<std::vector<UiEndpoint>> ReadDocument(const std::string& file);

	// everything which a scene file offers, such as for a game which checks its names at the start, or for tools.
	// Loads the file into a scene of its own without GPU and physics. Throws for a damaged one
	static SceneFileEndpoints ReadSceneFile(const std::filesystem::path& path, const AssetLibrary* assets = nullptr,
		const UiDocumentFinder& finder = {});

private:
	virtual void OnTrigger(const PhysicsTriggerEvent& event) override;
	virtual void OnContact(const PhysicsContactEvent& event) override;

	// one side of a touch. 'memory' keeps the component from when it began, since a destroyed entity has none at the end
	struct Side
	{
		Entity entity;
		std::optional<EndpointComponent> memory;
	};

	using Touch = std::array<Side, 2>;

private:
	Side MakeSide(const PhysicsBody* body, void* userData) const;
	Touch TakeTouch(const Side& first, const Side& second, EndpointKind endKind, bool isBeginning);
	// appends the events of the side, which are emitted after all were collected since listeners change the scene
	void Collect(const Side& side, Entity other, EndpointKind kind, std::vector<EndpointEvent>& result) const;
	void Send(const std::vector<EndpointEvent>& events);
	void Declare(std::vector<EndpointDeclaration>& declarations) const;
	// read again when the file changed. nullptr if it is not found
	const std::vector<UiEndpoint>* GetDocumentEndpoints(const std::string& document) const;

	struct Document
	{
		std::filesystem::file_time_type time;
		std::vector<UiEndpoint> endpoints;
	};

private:
	EventHub& m_events;
	Scene& m_scene;
	std::map<std::pair<std::uint32_t, std::uint32_t>, Touch> m_touches; // which need their components at the end
	UiDocumentFinder m_finder;
	mutable std::map<std::string, Document> m_documents; // by the file
	mutable std::set<std::string> m_missing; // which were logged
	EventSubscription m_source;
};
