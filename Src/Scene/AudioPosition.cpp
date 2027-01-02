#include "AudioPosition.h"
#include "Audio/AudioSystem.h"
#include "Error/ErrorHandler.h"
#include "Macros/ErrorMacros.h"
#include "Scene/Scene.h"

#include "Components/AudioSourceComponent.h"

namespace
{
	struct SavedAudioPosition
	{
		double seconds = 0.0; // see AudioSource::GetPosition
	};

	void Describe(TypeBuilder<SavedAudioPosition>& type)
	{
		type.SetName("AudioPosition");
		type.Field("seconds", &SavedAudioPosition::seconds);
	}

	// 0 without a source, and for one whose audio system is gone
	double GetPosition(const AudioSourceComponent* audio)
	{
		if (audio == nullptr || audio->source == nullptr)
			return 0.0;

		try
		{
			return audio->source->GetPosition();
		}
		catch (const ErrorHandler::ObjectStateException&)
		{
			return 0.0;
		}
	}
}

ComponentType AudioPosition::CreateComponentType()
{
	ComponentType type;
	type.name = GetType<SavedAudioPosition>().GetName();
	type.needsAudio = true;
	type.isHidden = true;

	type.has = [](const Registry& registry, Entity entity) { return GetPosition(registry.TryGet<AudioSourceComponent>(entity)) != 0.0; };

	// a sound of an instance starts from the beginning. A source whose clip can't be saved is left out itself
	type.canWrite = [](ComponentSaveContext& context, Entity entity)
		{
			const AudioSourceComponent& audio = context.scene.GetRegistry().Get<AudioSourceComponent>(entity);

			return !context.isPrefab && audio.clip != nullptr && !audio.clip->GetPath().empty();
		};

	type.write = [](ComponentSaveContext& context, Entity entity)
		{
			context.writer.Write(SavedAudioPosition{ GetPosition(context.scene.GetRegistry().TryGet<AudioSourceComponent>(entity)) });
		};

	type.read = [](ComponentLoadContext& context, Entity entity)
		{
			SavedAudioPosition saved;

			THROW_INTERNAL_ERROR_IF("An audio position is damaged", !context.reader.Read(saved));

			// after the source is made
			context.afterBodies.push_back([&context, entity, saved]()
				{
					const AudioSourceComponent* audio = context.scene.GetRegistry().TryGet<AudioSourceComponent>(entity);

					if (audio == nullptr || audio->source == nullptr)
					{
						context.Report(entity, "AudioPosition", "there is no source which it belongs to");
						return;
					}

					// throws for a damaged value
					if (context.Try(entity, "AudioPosition", [&]() { audio->source->SetPosition(saved.seconds); }) && audio->source->GetPosition() != saved.seconds)
						context.issues.push_back(std::format("Entity {}: its clip is shorter than the position which was saved",
							context.scene.GetDisplayName(entity)));
				});
		};

	return type;
}
