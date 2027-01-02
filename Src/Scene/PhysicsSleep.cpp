#include "PhysicsSleep.h"
#include "Physics/PhysicsBody.h"
#include "Macros/ErrorMacros.h"
#include "Scene/Scene.h"

#include "Components/PhysicsComponent.h"

namespace
{
	// that there is the component says all
	struct SavedSleep
	{
	};

	void Describe(TypeBuilder<SavedSleep>& type)
	{
		type.SetName("PhysicsSleep");
	}
}

ComponentType PhysicsSleep::CreateComponentType()
{
	ComponentType type;
	type.name = GetType<SavedSleep>().GetName();
	type.needsPhysics = true;
	type.isHidden = true;

	type.has = [](const Registry& registry, Entity entity)
		{
			const PhysicsComponent* physics = registry.TryGet<PhysicsComponent>(entity);

			return physics != nullptr && physics->body->GetMotionType() == PhysicsMotionType::Dynamic && physics->body->IsSleeping();
		};

	// an instance is at another place, and a prefab made from it has to have the same bytes
	type.canWrite = [](ComponentSaveContext& context, Entity) { return !context.isPrefab; };

	type.write = [](ComponentSaveContext& context, Entity) { context.writer.Write(SavedSleep{}); };

	type.read = [](ComponentLoadContext& context, Entity entity)
		{
			SavedSleep saved;

			THROW_INTERNAL_ERROR_IF("A sleeping physics body is damaged", !context.reader.Read(saved));

			context.sleeping.push_back(entity);
		};

	return type;
}

void PhysicsSleep::Restore(Scene& scene, Entity entity)
{
	if (PhysicsComponent* physics = scene.GetRegistry().TryGet<PhysicsComponent>(entity))
		physics->body->RestoreSleep();
}
