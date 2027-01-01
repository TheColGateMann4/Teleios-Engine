#pragma once
#include "Audio/AudioReverbVolume.h"
#include "Particles/ParticleDescription.h"
#include "Physics/PhysicsShape.h"
#include "Physics/PhysicsTypes.h"
#include "Scene/MaterialDescription.h"
#include "Scene/PostProcessSettings.h"
#include "Scene/SceneEnvironment.h"
#include "Scene/Components/CameraComponent.h"
#include "Scene/Components/DirectionalLightComponent.h"
#include "Scene/Components/FreeCameraComponent.h"
#include "Scene/Components/InstancePropertiesComponent.h"
#include "Scene/Components/LightSphereComponent.h"
#include "Scene/Components/LodComponent.h"
#include "Scene/Components/MaterialComponent.h"
#include "Scene/Components/ModelComponent.h"
#include "Scene/Components/NavigationAgentComponent.h"
#include "Scene/Components/NavigationAreaComponent.h"
#include "Scene/Components/ParticleEffectComponent.h"
#include "Scene/Components/PointLightComponent.h"
#include "Scene/Components/PrefabComponent.h"
#include "Scene/Components/PrimitiveComponent.h"
#include "Scene/Components/SpotLightComponent.h"
#include "Scene/Components/ViewModelComponent.h"
#include "Scene/Components/WaterComponent.h"
#include "Serialization/TypeDescription.h"

// descriptions of the types of the engine, which games can use as fields of their own described types.
// Only saved data is described

// particles
void Describe(TypeBuilder<ParticleCurve::Key>& type);
void Describe(TypeBuilder<ParticleCurve>& type);
void Describe(TypeBuilder<ParticleGradient::Key>& type);
void Describe(TypeBuilder<ParticleGradient>& type);
void Describe(TypeBuilder<ParticleRange>& type);
void Describe(TypeBuilder<ParticleColorRange>& type);
void Describe(TypeBuilder<ParticleBurst>& type);
void Describe(EnumBuilder<ParticleShapeType>& type);
void Describe(EnumBuilder<ParticleShapeSource>& type);
void Describe(TypeBuilder<ParticleShape>& type);
void Describe(EnumBuilder<ParticleSimulationSpace>& type);
void Describe(TypeBuilder<ParticleForces>& type);
void Describe(EnumBuilder<ParticleFlipbookMode>& type);
void Describe(TypeBuilder<ParticleFlipbook>& type);
void Describe(EnumBuilder<ParticleRenderMode>& type);
void Describe(EnumBuilder<ParticleBlendMode>& type);
void Describe(TypeBuilder<ParticleRenderSettings>& type);
void Describe(TypeBuilder<ParticlePlane>& type);
void Describe(TypeBuilder<ParticleCollision>& type);
void Describe(TypeBuilder<ParticleEmitterDescription>& type);
void Describe(TypeBuilder<ParticleEffectDescription::Emitter>& type);
void Describe(TypeBuilder<ParticleEffectDescription>& type);

// environment and post process
void Describe(TypeBuilder<FogSettings>& type);
void Describe(EnumBuilder<SkyMode>& type);
void Describe(TypeBuilder<SkySettings>& type);
void Describe(TypeBuilder<SceneEnvironment>& type);
void Describe(EnumBuilder<ToneMapping>& type);
void Describe(TypeBuilder<BloomSettings>& type);
void Describe(TypeBuilder<AmbientOcclusionSettings>& type);
void Describe(TypeBuilder<PostProcessSettings>& type);

// audio and physics
void Describe(TypeBuilder<AudioReverbVolumeDescription>& type); // without the pose, which is taken from the entity
void Describe(EnumBuilder<PhysicsShapeType>& type);
void Describe(EnumBuilder<PhysicsMotionType>& type);
void Describe(TypeBuilder<PhysicsAxisLock>& type);

// components
void Describe(EnumBuilder<PrimitiveType>& type);
void Describe(TypeBuilder<PrimitiveDescription>& type);
void Describe(TypeBuilder<PrimitiveComponent>& type);
void Describe(TypeBuilder<CameraSettings>& type);
void Describe(TypeBuilder<CameraComponent>& type);
void Describe(TypeBuilder<FreeCameraComponent>& type);
void Describe(TypeBuilder<PointLightComponent>& type);
void Describe(TypeBuilder<SpotLightComponent>& type);
void Describe(TypeBuilder<DirectionalLightComponent>& type);
void Describe(TypeBuilder<LightSphereComponent>& type);
void Describe(TypeBuilder<WaterComponent>& type);
void Describe(TypeBuilder<NavigationAgentComponent>& type);
void Describe(TypeBuilder<NavigationAreaComponent>& type);
void Describe(TypeBuilder<ParticleEffectComponent>& type);
void Describe(TypeBuilder<LodLevel>& type);
void Describe(TypeBuilder<LodComponent>& type);
void Describe(TypeBuilder<MaterialComponent>& type);
void Describe(TypeBuilder<ModelComponent>& type);
void Describe(TypeBuilder<ViewModelComponent>& type);
void Describe(TypeBuilder<InstancePropertiesComponent>& type);
void Describe(TypeBuilder<PrefabComponent>& type);
