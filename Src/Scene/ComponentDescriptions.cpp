#include "ComponentDescriptions.h"
#include "Scene/SceneLimits.h"

#include <cfloat>

// limits keep damaged files from values which would throw, divide by zero or break the math

namespace
{
	constexpr double largest = FLT_MAX;

	// for values which only have to be finite
	template<class T, class F, class Owner>
	void Finite(TypeBuilder<T>& type, std::string name, F Owner::* member)
	{
		type.Field(std::move(name), member).SetLimits(-largest, largest);
	}
}

void Describe(TypeBuilder<ParticleCurve::Key>& type)
{
	type.SetName("ParticleCurveKey");
	Finite(type, "time", &ParticleCurve::Key::time);
	Finite(type, "value", &ParticleCurve::Key::value);
}

void Describe(TypeBuilder<ParticleCurve>& type)
{
	type.SetName("ParticleCurve");
	type.Field("keys", &ParticleCurve::m_keys);
	type.Field("count", &ParticleCurve::m_count).SetLimits(0.0, particleCurveMaxKeys);
}

void Describe(TypeBuilder<ParticleGradient::Key>& type)
{
	type.SetName("ParticleGradientKey");
	Finite(type, "time", &ParticleGradient::Key::time);
	type.Field("color", &ParticleGradient::Key::color);
}

void Describe(TypeBuilder<ParticleGradient>& type)
{
	type.SetName("ParticleGradient");
	type.Field("keys", &ParticleGradient::m_keys);
	type.Field("count", &ParticleGradient::m_count).SetLimits(0.0, particleCurveMaxKeys);
}

void Describe(TypeBuilder<ParticleRange>& type)
{
	type.SetName("ParticleRange");
	Finite(type, "min", &ParticleRange::min);
	Finite(type, "max", &ParticleRange::max);
}

void Describe(TypeBuilder<ParticleColorRange>& type)
{
	type.SetName("ParticleColorRange");
	type.Field("min", &ParticleColorRange::min);
	type.Field("max", &ParticleColorRange::max);
}

void Describe(TypeBuilder<ParticleBurst>& type)
{
	type.SetName("ParticleBurst");
	Finite(type, "time", &ParticleBurst::time);
	type.Field("count", &ParticleBurst::count);
	type.Field("repeatInterval", &ParticleBurst::repeatInterval).SetLimits(0.0, largest);
}

void Describe(EnumBuilder<ParticleShapeType>& type)
{
	type.SetName("ParticleShapeType");
	type.Value("Point", ParticleShapeType::Point);
	type.Value("Sphere", ParticleShapeType::Sphere);
	type.Value("Hemisphere", ParticleShapeType::Hemisphere);
	type.Value("Cone", ParticleShapeType::Cone);
	type.Value("Box", ParticleShapeType::Box);
	type.Value("Circle", ParticleShapeType::Circle);
	type.Value("Edge", ParticleShapeType::Edge);
}

void Describe(EnumBuilder<ParticleShapeSource>& type)
{
	type.SetName("ParticleShapeSource");
	type.Value("Volume", ParticleShapeSource::Volume);
	type.Value("Surface", ParticleShapeSource::Surface);
}

void Describe(TypeBuilder<ParticleShape>& type)
{
	type.SetName("ParticleShape");
	type.Field("type", &ParticleShape::type);
	type.Field("source", &ParticleShape::source);
	Finite(type, "radius", &ParticleShape::radius);
	Finite(type, "angle", &ParticleShape::angle);
	Finite(type, "length", &ParticleShape::length);
	type.Field("halfExtents", &ParticleShape::halfExtents);
}

void Describe(EnumBuilder<ParticleSimulationSpace>& type)
{
	type.SetName("ParticleSimulationSpace");
	type.Value("World", ParticleSimulationSpace::World);
	type.Value("Local", ParticleSimulationSpace::Local);
}

void Describe(TypeBuilder<ParticleForces>& type)
{
	type.SetName("ParticleForces");
	Finite(type, "gravityFactor", &ParticleForces::gravityFactor);
	Finite(type, "drag", &ParticleForces::drag);
	type.Field("acceleration", &ParticleForces::acceleration);
	type.Field("wind", &ParticleForces::wind);
	Finite(type, "noiseStrength", &ParticleForces::noiseStrength);
	Finite(type, "noiseFrequency", &ParticleForces::noiseFrequency);
	Finite(type, "noiseSpeed", &ParticleForces::noiseSpeed);
}

void Describe(EnumBuilder<ParticleFlipbookMode>& type)
{
	type.SetName("ParticleFlipbookMode");
	type.Value("FramesPerSecond", ParticleFlipbookMode::FramesPerSecond);
	type.Value("OverLife", ParticleFlipbookMode::OverLife);
}

void Describe(TypeBuilder<ParticleFlipbook>& type)
{
	type.SetName("ParticleFlipbook");
	type.Field("columns", &ParticleFlipbook::columns).SetLimits(1.0, 1024.0);
	type.Field("rows", &ParticleFlipbook::rows).SetLimits(1.0, 1024.0);
	type.Field("mode", &ParticleFlipbook::mode);
	Finite(type, "framesPerSecond", &ParticleFlipbook::framesPerSecond);
	type.Field("randomStartFrame", &ParticleFlipbook::randomStartFrame);
}

void Describe(EnumBuilder<ParticleRenderMode>& type)
{
	type.SetName("ParticleRenderMode");
	type.Value("Billboard", ParticleRenderMode::Billboard);
	type.Value("StretchedBillboard", ParticleRenderMode::StretchedBillboard);
	type.Value("Trail", ParticleRenderMode::Trail);
	type.Value("Mesh", ParticleRenderMode::Mesh);
}

void Describe(EnumBuilder<ParticleBlendMode>& type)
{
	type.SetName("ParticleBlendMode");
	type.Value("Alpha", ParticleBlendMode::Alpha);
	type.Value("Additive", ParticleBlendMode::Additive);
}

void Describe(TypeBuilder<ParticleRenderSettings>& type)
{
	type.SetName("ParticleRenderSettings");
	type.Field("mode", &ParticleRenderSettings::mode);
	type.Field("blend", &ParticleRenderSettings::blend);
	type.Field("lit", &ParticleRenderSettings::lit);
	Finite(type, "intensity", &ParticleRenderSettings::intensity);
	Finite(type, "softnessDistance", &ParticleRenderSettings::softnessDistance);
	type.Field("texturePath", &ParticleRenderSettings::texturePath);
	type.Field("meshPath", &ParticleRenderSettings::meshPath);
	Finite(type, "stretchPerSpeed", &ParticleRenderSettings::stretchPerSpeed);
	type.Field("trailSegments", &ParticleRenderSettings::trailSegments);
	Finite(type, "trailDuration", &ParticleRenderSettings::trailDuration);
	type.Field("trailWidth", &ParticleRenderSettings::trailWidth);
}

void Describe(TypeBuilder<ParticlePlane>& type)
{
	type.SetName("ParticlePlane");
	type.Field("normal", &ParticlePlane::normal);
	Finite(type, "offset", &ParticlePlane::offset);
}

void Describe(TypeBuilder<ParticleCollision>& type)
{
	type.SetName("ParticleCollision");
	type.Field("planes", &ParticleCollision::planes);
	Finite(type, "bounce", &ParticleCollision::bounce);
	Finite(type, "friction", &ParticleCollision::friction);
	Finite(type, "lifetimeLoss", &ParticleCollision::lifetimeLoss);
	Finite(type, "radiusScale", &ParticleCollision::radiusScale);
	type.Field("kill", &ParticleCollision::kill);
}

void Describe(TypeBuilder<ParticleEmitterDescription>& type)
{
	using Emitter = ParticleEmitterDescription;

	type.SetName("ParticleEmitter");

	// the emitter allocates for all of them at once
	type.Field("maxParticles", &Emitter::maxParticles).SetLimits(1.0, 5.0 * SceneLimits::maxParticles);
	type.Field("rate", &Emitter::rate).SetLimits(0.0, largest);
	type.Field("bursts", &Emitter::bursts);
	type.Field("duration", &Emitter::duration).SetLimits(0.0001, largest);
	type.Field("looping", &Emitter::looping);
	Finite(type, "startDelay", &Emitter::startDelay);
	type.Field("shape", &Emitter::shape);
	type.Field("lifetime", &Emitter::lifetime);
	type.Field("speed", &Emitter::speed);
	type.Field("size", &Emitter::size);
	type.Field("rotation", &Emitter::rotation);
	type.Field("angularSpeed", &Emitter::angularSpeed);
	type.Field("color", &Emitter::color);
	Finite(type, "inheritVelocity", &Emitter::inheritVelocity);
	type.Field("space", &Emitter::space);
	type.Field("forces", &Emitter::forces);
	type.Field("sizeOverLife", &Emitter::sizeOverLife);
	type.Field("speedOverLife", &Emitter::speedOverLife);
	type.Field("alphaOverLife", &Emitter::alphaOverLife);
	type.Field("colorOverLife", &Emitter::colorOverLife);
	type.Field("flipbook", &Emitter::flipbook);
	type.Field("render", &Emitter::render);
	type.Field("collision", &Emitter::collision);
	Finite(type, "lodStartDistance", &Emitter::lodStartDistance);
	Finite(type, "lodEndDistance", &Emitter::lodEndDistance);
	type.Field("seed", &Emitter::seed);
}

void Describe(TypeBuilder<ParticleEffectDescription::Emitter>& type)
{
	type.SetName("ParticleEffectEmitter");
	type.Field("description", &ParticleEffectDescription::Emitter::description);
	type.Field("offset", &ParticleEffectDescription::Emitter::offset);
}

void Describe(TypeBuilder<ParticleEffectDescription>& type)
{
	type.SetName("ParticleEffectDescription");
	type.Field("emitters", &ParticleEffectDescription::emitters);
}

void Describe(TypeBuilder<FogSettings>& type)
{
	type.SetName("Fog");
	type.Field("enabled", &FogSettings::enabled);
	type.Field("color", &FogSettings::color);
	type.Field("density", &FogSettings::density).SetLimits(0.0, largest);
	type.Field("startDistance", &FogSettings::startDistance).SetLimits(0.0, largest);
	type.Field("heightFalloff", &FogSettings::heightFalloff).SetLimits(0.0, largest);
}

void Describe(EnumBuilder<SkyMode>& type)
{
	type.SetName("SkyMode");
	type.Value("Texture", SkyMode::Texture);
	type.Value("Gradient", SkyMode::Gradient);
}

void Describe(TypeBuilder<SkySettings>& type)
{
	type.SetName("Sky");
	type.Field("mode", &SkySettings::mode);
	type.Field("zenith", &SkySettings::zenith);
	type.Field("horizon", &SkySettings::horizon);
	type.Field("ground", &SkySettings::ground);
	type.Field("sunColor", &SkySettings::sunColor);
	type.Field("sunDiscSize", &SkySettings::sunDiscSize).SetLimits(0.0, largest);
	Finite(type, "sunGlow", &SkySettings::sunGlow);
	type.Field("moonColor", &SkySettings::moonColor);
	type.Field("moonDiscSize", &SkySettings::moonDiscSize).SetLimits(0.0, largest);
	Finite(type, "starAmount", &SkySettings::starAmount);
}

void Describe(TypeBuilder<SceneEnvironment>& type)
{
	type.SetName("SceneEnvironment");
	type.Field("ambientSky", &SceneEnvironment::ambientSky);
	type.Field("ambientGround", &SceneEnvironment::ambientGround);
	type.Field("fog", &SceneEnvironment::fog);
	type.Field("sky", &SceneEnvironment::sky);
}

void Describe(EnumBuilder<ToneMapping>& type)
{
	type.SetName("ToneMapping");
	type.Value("None", ToneMapping::None);
	type.Value("Aces", ToneMapping::Aces);
	type.Value("Reinhard", ToneMapping::Reinhard);
	type.Value("Neutral", ToneMapping::Neutral);
}

void Describe(TypeBuilder<BloomSettings>& type)
{
	type.SetName("Bloom");
	type.Field("enabled", &BloomSettings::enabled);
	type.Field("threshold", &BloomSettings::threshold).SetLimits(0.0, largest);
	type.Field("knee", &BloomSettings::knee).SetLimits(0.0, largest);
	type.Field("intensity", &BloomSettings::intensity).SetLimits(0.0, 1.0);
	type.Field("scatter", &BloomSettings::scatter).SetLimits(0.0, 1.0);
}

void Describe(TypeBuilder<AmbientOcclusionSettings>& type)
{
	type.SetName("AmbientOcclusion");
	type.Field("enabled", &AmbientOcclusionSettings::enabled);
	type.Field("radius", &AmbientOcclusionSettings::radius).SetLimits(0.001, largest);
	type.Field("intensity", &AmbientOcclusionSettings::intensity).SetLimits(0.0, largest);
	type.Field("power", &AmbientOcclusionSettings::power).SetLimits(0.0, largest);
	type.Field("fadeDistance", &AmbientOcclusionSettings::fadeDistance).SetLimits(0.001, largest);
}

void Describe(TypeBuilder<PostProcessSettings>& type)
{
	type.SetName("PostProcess");
	type.Field("exposure", &PostProcessSettings::exposure).SetLimits(-100.0, 100.0);
	type.Field("toneMapping", &PostProcessSettings::toneMapping);
	type.Field("colorFilter", &PostProcessSettings::colorFilter);
	type.Field("contrast", &PostProcessSettings::contrast).SetLimits(0.0, largest);
	type.Field("saturation", &PostProcessSettings::saturation).SetLimits(0.0, largest);
	type.Field("vignetteStrength", &PostProcessSettings::vignetteStrength).SetLimits(0.0, 1.0);
	Finite(type, "vignetteRadius", &PostProcessSettings::vignetteRadius);
	type.Field("vignetteSoftness", &PostProcessSettings::vignetteSoftness).SetLimits(0.001, largest);
	type.Field("srgbOutput", &PostProcessSettings::srgbOutput);
	type.Field("bloom", &PostProcessSettings::bloom);
	type.Field("ambientOcclusion", &PostProcessSettings::ambientOcclusion);
}

void Describe(TypeBuilder<AudioReverbVolumeDescription>& type)
{
	using Volume = AudioReverbVolumeDescription;

	type.SetName("ReverbVolume");
	type.Field("halfExtents", &Volume::halfExtents).SetLimits(0.001, largest);
	type.Field("decayTime", &Volume::decayTime).SetLimits(0.001, largest);
	type.Field("damping", &Volume::damping).SetLimits(0.0, 1.0);
	type.Field("wetMix", &Volume::wetMix).SetLimits(0.0, 1.0);
	type.Field("fadeDistance", &Volume::fadeDistance).SetLimits(0.0, largest);
	type.Field("reflectionsScale", &Volume::reflectionsScale).SetLimits(0.0, 1.0);
	type.Field("priority", &Volume::priority);
	type.Field("isEnabled", &Volume::isEnabled);
}

void Describe(EnumBuilder<PhysicsShapeType>& type)
{
	type.SetName("PhysicsShapeType");
	type.Value("Box", PhysicsShapeType::Box);
	type.Value("Sphere", PhysicsShapeType::Sphere);
	type.Value("Capsule", PhysicsShapeType::Capsule);
	type.Value("Pyramid", PhysicsShapeType::Pyramid);
	type.Value("Convex", PhysicsShapeType::Convex);
	type.Value("Mesh", PhysicsShapeType::Mesh);
	type.Value("Compound", PhysicsShapeType::Compound);
	type.Value("HeightField", PhysicsShapeType::HeightField);
}

void Describe(EnumBuilder<PhysicsMotionType>& type)
{
	type.SetName("PhysicsMotionType");
	type.Value("Static", PhysicsMotionType::Static);
	type.Value("Kinematic", PhysicsMotionType::Kinematic);
	type.Value("Dynamic", PhysicsMotionType::Dynamic);
}

void Describe(TypeBuilder<PhysicsAxisLock>& type)
{
	type.SetName("PhysicsAxisLock");
	type.Field("linearX", &PhysicsAxisLock::linearX);
	type.Field("linearY", &PhysicsAxisLock::linearY);
	type.Field("linearZ", &PhysicsAxisLock::linearZ);
	type.Field("angularX", &PhysicsAxisLock::angularX);
	type.Field("angularY", &PhysicsAxisLock::angularY);
	type.Field("angularZ", &PhysicsAxisLock::angularZ);
}

void Describe(EnumBuilder<PrimitiveType>& type)
{
	type.SetName("PrimitiveType");
	type.Value("Box", PrimitiveType::Box);
	type.Value("Sphere", PrimitiveType::Sphere);
	type.Value("Capsule", PrimitiveType::Capsule);
	type.Value("Pyramid", PrimitiveType::Pyramid);
	type.Value("Plane", PrimitiveType::Plane);
}

void Describe(TypeBuilder<PrimitiveDescription>& type)
{
	type.SetName("PrimitiveDescription");
	type.Field("type", &PrimitiveDescription::type);
	type.Field("halfExtents", &PrimitiveDescription::halfExtents).SetLimits(0.0, largest); // planes have 0 along y
	type.Field("radius", &PrimitiveDescription::radius).SetLimits(0.0, largest);
	type.Field("height", &PrimitiveDescription::height).SetLimits(0.0, largest);
}

void Describe(TypeBuilder<PrimitiveComponent>& type)
{
	type.SetName("Primitive");
	type.Field("description", &PrimitiveComponent::description);
}

void Describe(TypeBuilder<CameraSettings>& type)
{
	constexpr double smallestAngle = 0.001;
	constexpr double largestAngle = 3.14;

	type.SetName("CameraSettings");
	type.Field("fovAngleY", &CameraSettings::fovAngleY).SetLimits(smallestAngle, largestAngle);
	type.Field("aspectRatio", &CameraSettings::aspectRatio).SetLimits(0.001, 1000.0);
	type.Field("nearZ", &CameraSettings::nearZ).SetLimits(0.0001, largest);
	type.Field("farZ", &CameraSettings::farZ).SetLimits(0.0001, largest);
	type.Field("matchViewportAspect", &CameraSettings::matchViewportAspect);
	type.Field("viewModelFovAngleY", &CameraSettings::viewModelFovAngleY).SetLimits(smallestAngle, largestAngle);
	type.Field("viewModelNearZ", &CameraSettings::viewModelNearZ).SetLimits(0.0001, largest);
	type.Field("viewModelFarZ", &CameraSettings::viewModelFarZ).SetLimits(0.0001, largest);
}

void Describe(TypeBuilder<CameraComponent>& type)
{
	type.SetName("Camera");
	type.Field("settings", &CameraComponent::settings);
}

void Describe(TypeBuilder<FreeCameraComponent>& type)
{
	type.SetName("FreeCamera");
	Finite(type, "pitch", &FreeCameraComponent::pitch);
	Finite(type, "yaw", &FreeCameraComponent::yaw);
	Finite(type, "sensitivity", &FreeCameraComponent::sensitivity);
	Finite(type, "speed", &FreeCameraComponent::speed);
	Finite(type, "fastSpeed", &FreeCameraComponent::fastSpeed);
}

void Describe(TypeBuilder<PointLightComponent>& type)
{
	type.SetName("PointLight");
	type.Field("color", &PointLightComponent::color);
	type.Field("attenuationQuadratic", &PointLightComponent::attenuationQuadratic).SetLimits(0.0, largest);
	type.Field("attenuationLinear", &PointLightComponent::attenuationLinear).SetLimits(0.0, largest);
	type.Field("attenuationConstant", &PointLightComponent::attenuationConstant).SetLimits(0.0, largest);
	type.Field("range", &PointLightComponent::range).SetLimits(0.001, largest);
	type.Field("castsShadows", &PointLightComponent::castsShadows);
	type.Field("shadowPriority", &PointLightComponent::shadowPriority);
}

void Describe(TypeBuilder<SpotLightComponent>& type)
{
	type.SetName("SpotLight");
	type.Field("color", &SpotLightComponent::color);
	type.Field("attenuationQuadratic", &SpotLightComponent::attenuationQuadratic).SetLimits(0.0, largest);
	type.Field("attenuationLinear", &SpotLightComponent::attenuationLinear).SetLimits(0.0, largest);
	type.Field("attenuationConstant", &SpotLightComponent::attenuationConstant).SetLimits(0.0, largest);
	type.Field("range", &SpotLightComponent::range).SetLimits(0.001, largest);
	type.Field("innerAngle", &SpotLightComponent::innerAngle).SetLimits(0.0, DirectX::XM_PIDIV2);
	type.Field("outerAngle", &SpotLightComponent::outerAngle).SetLimits(0.0, DirectX::XM_PIDIV2);
	type.Field("castsShadows", &SpotLightComponent::castsShadows);
	type.Field("shadowPriority", &SpotLightComponent::shadowPriority);
}

void Describe(TypeBuilder<DirectionalLightComponent>& type)
{
	type.SetName("DirectionalLight");
	type.Field("color", &DirectionalLightComponent::color);
	type.Field("castsShadows", &DirectionalLightComponent::castsShadows);
	type.Field("shadowDistance", &DirectionalLightComponent::shadowDistance).SetLimits(0.0, largest);
}

void Describe(TypeBuilder<LightSphereComponent>& type)
{
	type.SetName("LightSphere");
	type.Field("diameter", &LightSphereComponent::diameter).SetLimits(0.0, largest);
	// more doesn't fit into 16 bit indices
	type.Field("tesselation", &LightSphereComponent::tesselation).SetLimits(3.0, 180.0);
}

void Describe(TypeBuilder<NavigationAgentComponent>& type)
{
	type.SetName("NavigationAgent");
	type.Field("radius", &NavigationAgentComponent::radius).SetLimits(0.01, largest);
	type.Field("height", &NavigationAgentComponent::height).SetLimits(0.01, largest);
	type.Field("speed", &NavigationAgentComponent::speed).SetLimits(0.0, largest);
	type.Field("acceleration", &NavigationAgentComponent::acceleration).SetLimits(0.0, largest);
	type.Field("separation", &NavigationAgentComponent::separation).SetLimits(0.0, largest);
	Finite(type, "baseOffset", &NavigationAgentComponent::baseOffset);
	type.Field("turnSpeed", &NavigationAgentComponent::turnSpeed).SetLimits(0.0, largest);
	type.Field("movesTransform", &NavigationAgentComponent::movesTransform);
	type.Field("agentType", &NavigationAgentComponent::agentType);
}

void Describe(TypeBuilder<NavigationAreaComponent>& type)
{
	type.SetName("NavigationArea");
	type.Field("area", &NavigationAreaComponent::area).SetLimits(0.0, static_cast<double>(NavigationAreas::count - 1));
	type.Field("isBox", &NavigationAreaComponent::isBox);
	type.Field("halfExtents", &NavigationAreaComponent::halfExtents).SetLimits(0.0, largest);
}

void Describe(TypeBuilder<WaterComponent>& type)
{
	type.SetName("Water");
	type.Field("size", &WaterComponent::size).SetLimits(0.0, largest);
	type.Field("color", &WaterComponent::color);
	type.Field("clarity", &WaterComponent::clarity).SetLimits(0.01, largest);
	type.Field("waveSize", &WaterComponent::waveSize).SetLimits(0.01, largest);
	Finite(type, "waveStrength", &WaterComponent::waveStrength);
	Finite(type, "waveSpeed", &WaterComponent::waveSpeed);
	type.Field("roughness", &WaterComponent::roughness).SetLimits(0.0, 1.0);
}

void Describe(TypeBuilder<ParticleEffectComponent>& type)
{
	type.SetName("ParticleEffect");
	type.Field("description", &ParticleEffectComponent::description);
	type.Field("playing", &ParticleEffectComponent::playing);
	type.Field("destroyWhenFinished", &ParticleEffectComponent::destroyWhenFinished);
}

void Describe(TypeBuilder<LodLevel>& type)
{
	type.SetName("LodLevel");
	type.Field("minScreenSize", &LodLevel::minScreenSize).SetLimits(0.0, largest);
	type.Field("meshes", &LodLevel::meshes);
}

void Describe(TypeBuilder<LodComponent>& type)
{
	type.SetName("LevelsOfDetail");
	type.Field("levels", &LodComponent::levels);
}

void Describe(TypeBuilder<MaterialComponent>& type)
{
	type.SetName("MaterialList");
	type.Field("materials", &MaterialComponent::materials);
}

void Describe(TypeBuilder<ModelComponent>& type)
{
	type.SetName("Model");
	type.Field("filePath", &ModelComponent::filePath);
	type.Field("importScale", &ModelComponent::importScale).SetLimits(-largest, largest);
	type.Field("nodeName", &ModelComponent::nodeName);
}

void Describe(TypeBuilder<PrefabComponent>& type)
{
	type.SetName("PrefabComponent");
	type.Field("prefab", &PrefabComponent::prefab);
}

void Describe(TypeBuilder<InstancePropertiesComponent>& type)
{
	type.SetName("InstanceProperties");
	type.Field("tint", &InstancePropertiesComponent::tint).SetLimits(0.0, largest);
	type.Field("data", &InstancePropertiesComponent::data).SetLimits(-largest, largest);
}

void Describe(TypeBuilder<ViewModelComponent>& type)
{
	type.SetName("ViewModel");
}
