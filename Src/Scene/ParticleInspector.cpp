#include "ParticleInspector.h"

#include "Scene.h"
#include "Components/ParticleEffectComponent.h"

#include <imgui.h>

#include <algorithm>
#include <cstdio>

// every function returns true if it changed a value
namespace
{
	bool DrawCount(const char* label, std::uint32_t& value, std::uint32_t minimum, std::uint32_t maximum)
	{
		if (!ImGui::DragScalar(label, ImGuiDataType_U32, &value, 1.0f, &minimum, &maximum, "%u", ImGuiSliderFlags_AlwaysClamp))
			return false;

		value = std::clamp(value, minimum, maximum);
		return true;
	}

	bool DrawFloat(const char* label, float& value, float minimum, float maximum, float speed = 0.01f)
	{
		return ImGui::DragFloat(label, &value, speed, minimum, maximum, "%.3f", ImGuiSliderFlags_AlwaysClamp);
	}

	bool DrawVector(const char* label, DirectX::XMFLOAT3& value)
	{
		return ImGui::DragFloat3(label, &value.x, 0.01f);
	}

	bool DrawRange(const char* label, ParticleRange& range, float speed = 0.01f)
	{
		return ImGui::DragFloatRange2(label, &range.min, &range.max, speed);
	}

	template<class T, std::size_t Size>
	bool DrawEnum(const char* label, T& value, const char* const (&names)[Size])
	{
		int index = static_cast<int>(value);

		if (!ImGui::Combo(label, &index, names, static_cast<int>(Size)))
			return false;

		value = static_cast<T>(index);
		return true;
	}

	// applied with enter, so that half typed paths are not loaded
	bool DrawPath(const char* label, std::string& path)
	{
		char buffer[256] = {};
		std::snprintf(buffer, sizeof(buffer), "%s", path.c_str());

		if (!ImGui::InputText(label, buffer, sizeof(buffer), ImGuiInputTextFlags_EnterReturnsTrue))
			return false;

		path = buffer;
		return true;
	}

	bool DrawValue(float& value)
	{
		return DrawFloat("value", value, 0.0f, 100.0f);
	}

	bool DrawValue(DirectX::XMFLOAT4& value)
	{
		return ImGui::ColorEdit4("color", &value.x, ImGuiColorEditFlags_Float);
	}

	float& GetValue(ParticleCurve::Key& key)
	{
		return key.value;
	}

	DirectX::XMFLOAT4& GetValue(ParticleGradient::Key& key)
	{
		return key.color;
	}

	// curves can only be added to, so they are rebuilt
	template<class Curve>
	bool DrawCurve(const char* label, Curve& curve)
	{
		if (!ImGui::TreeNode(label))
			return false;

		std::vector<typename Curve::Key> keys;

		for (std::uint32_t i = 0; i < curve.GetKeyCount(); i++)
			keys.push_back(curve.GetKey(i));

		bool changed = false;

		for (std::size_t i = 0; i < keys.size(); i++)
		{
			ImGui::PushID(static_cast<int>(i));
			changed |= DrawFloat("time", keys[i].time, 0.0f, 1.0f);
			changed |= DrawValue(GetValue(keys[i]));

			if (ImGui::SmallButton("Remove key"))
			{
				keys.erase(keys.begin() + static_cast<std::ptrdiff_t>(i));
				changed = true;
			}

			ImGui::PopID();
		}

		if (keys.size() < particleCurveMaxKeys && ImGui::SmallButton("Add key"))
		{
			typename Curve::Key key;
			key.time = 1.0f;
			keys.push_back(key);
			changed = true;
		}

		if (changed)
		{
			curve = {};

			for (const typename Curve::Key& key : keys)
				curve.Add(key.time, GetValue(const_cast<typename Curve::Key&>(key)));
		}

		ImGui::TreePop();

		return changed;
	}

	bool DrawEmission(ParticleEmitterDescription& description)
	{
		bool changed = false;

		changed |= DrawCount("maxParticles", description.maxParticles, 1, SceneLimits::maxParticles);
		changed |= DrawFloat("rate", description.rate, 0.0f, 100000.0f, 1.0f);
		changed |= DrawFloat("duration", description.duration, 0.01f, 1000.0f);
		changed |= ImGui::Checkbox("looping", &description.looping);
		changed |= DrawFloat("startDelay", description.startDelay, 0.0f, 100.0f);
		changed |= DrawCount("seed", description.seed, 0, UINT32_MAX);

		if (ImGui::TreeNode("Bursts"))
		{
			for (std::size_t i = 0; i < description.bursts.size(); i++)
			{
				ParticleBurst& burst = description.bursts[i];

				ImGui::PushID(static_cast<int>(i));
				changed |= DrawFloat("time", burst.time, 0.0f, 1000.0f);
				changed |= DrawCount("count", burst.count, 0, SceneLimits::maxParticles);
				changed |= DrawFloat("repeatInterval", burst.repeatInterval, 0.0f, 1000.0f);

				const bool remove = ImGui::SmallButton("Remove burst");
				ImGui::PopID();

				if (remove)
				{
					description.bursts.erase(description.bursts.begin() + static_cast<std::ptrdiff_t>(i));
					changed = true;
					break;
				}
			}

			if (ImGui::SmallButton("Add burst"))
			{
				description.bursts.push_back({ 0.0f, 10, 0.0f });
				changed = true;
			}

			ImGui::TreePop();
		}

		if (ImGui::TreeNode("Shape"))
		{
			ParticleShape& shape = description.shape;

			changed |= DrawEnum("type", shape.type, { "Point", "Sphere", "Hemisphere", "Cone", "Box", "Circle", "Edge" });
			changed |= DrawEnum("source", shape.source, { "Volume", "Surface" });
			changed |= DrawFloat("radius", shape.radius, 0.0f, 1000.0f);
			changed |= ImGui::SliderAngle("angle", &shape.angle, 0.0f, 90.0f);
			changed |= DrawFloat("length", shape.length, 0.0f, 1000.0f);
			changed |= DrawVector("halfExtents", shape.halfExtents);

			ImGui::TreePop();
		}

		return changed;
	}

	bool DrawStartValues(ParticleEmitterDescription& description)
	{
		bool changed = false;

		changed |= DrawRange("lifetime", description.lifetime);
		changed |= DrawRange("speed", description.speed);
		changed |= DrawRange("size", description.size);
		changed |= DrawRange("rotation", description.rotation);
		changed |= DrawRange("angularSpeed", description.angularSpeed);
		changed |= ImGui::ColorEdit4("colorMin", &description.color.min.x, ImGuiColorEditFlags_Float);
		changed |= ImGui::ColorEdit4("colorMax", &description.color.max.x, ImGuiColorEditFlags_Float);
		changed |= DrawFloat("inheritVelocity", description.inheritVelocity, -10.0f, 10.0f);
		changed |= DrawEnum("space", description.space, { "World", "Local" });
		changed |= DrawFloat("lodStartDistance", description.lodStartDistance, 0.0f, 10000.0f, 0.5f);
		changed |= DrawFloat("lodEndDistance", description.lodEndDistance, 0.0f, 10000.0f, 0.5f);

		return changed;
	}

	bool DrawForces(ParticleForces& forces)
	{
		bool changed = false;

		changed |= DrawFloat("gravityFactor", forces.gravityFactor, -10.0f, 10.0f);
		changed |= DrawFloat("drag", forces.drag, 0.0f, 100.0f);
		changed |= DrawVector("acceleration", forces.acceleration);
		changed |= DrawVector("wind", forces.wind);
		changed |= DrawFloat("noiseStrength", forces.noiseStrength, -100.0f, 100.0f);
		changed |= DrawFloat("noiseFrequency", forces.noiseFrequency, 0.0f, 100.0f);
		changed |= DrawFloat("noiseSpeed", forces.noiseSpeed, 0.0f, 100.0f);

		return changed;
	}

	bool DrawRendering(ParticleEmitterDescription& description)
	{
		ParticleRenderSettings& render = description.render;
		ParticleFlipbook& flipbook = description.flipbook;

		bool changed = false;

		changed |= DrawEnum("mode", render.mode, { "Billboard", "StretchedBillboard", "Trail", "Mesh" });
		changed |= DrawEnum("blend", render.blend, { "Alpha", "Additive" });
		changed |= ImGui::Checkbox("lit", &render.lit);
		changed |= DrawFloat("intensity", render.intensity, 0.0f, 100.0f);
		changed |= DrawFloat("softnessDistance", render.softnessDistance, 0.0f, 100.0f);
		changed |= DrawPath("texturePath", render.texturePath);
		changed |= DrawPath("meshPath", render.meshPath);
		changed |= DrawFloat("stretchPerSpeed", render.stretchPerSpeed, 0.0f, 10.0f);
		changed |= DrawCount("trailSegments", render.trailSegments, 1, ParticleEmitter::maxTrailSegments);
		changed |= DrawFloat("trailDuration", render.trailDuration, 0.01f, 100.0f);
		changed |= DrawCurve("trailWidth", render.trailWidth);

		changed |= DrawCount("flipbook columns", flipbook.columns, 1, 64);
		changed |= DrawCount("flipbook rows", flipbook.rows, 1, 64);
		changed |= DrawEnum("flipbook mode", flipbook.mode, { "FramesPerSecond", "OverLife" });
		changed |= DrawFloat("framesPerSecond", flipbook.framesPerSecond, 0.0f, 240.0f, 0.5f);
		changed |= ImGui::Checkbox("randomStartFrame", &flipbook.randomStartFrame);

		return changed;
	}

	bool DrawCollision(ParticleCollision& collision)
	{
		bool changed = false;

		for (std::size_t i = 0; i < collision.planes.size(); i++)
		{
			ImGui::PushID(static_cast<int>(i));
			changed |= DrawVector("normal", collision.planes[i].normal);
			changed |= DrawFloat("offset", collision.planes[i].offset, -10000.0f, 10000.0f);

			const bool remove = ImGui::SmallButton("Remove plane");
			ImGui::PopID();

			if (remove)
			{
				collision.planes.erase(collision.planes.begin() + static_cast<std::ptrdiff_t>(i));
				changed = true;
				break;
			}
		}

		if (ImGui::SmallButton("Add plane"))
		{
			collision.planes.push_back({});
			changed = true;
		}

		changed |= DrawFloat("bounce", collision.bounce, 0.0f, 1.0f);
		changed |= DrawFloat("friction", collision.friction, 0.0f, 1.0f);
		changed |= DrawFloat("lifetimeLoss", collision.lifetimeLoss, 0.0f, 1.0f);
		changed |= DrawFloat("radiusScale", collision.radiusScale, 0.0f, 10.0f);
		changed |= ImGui::Checkbox("kill", &collision.kill);

		return changed;
	}

	bool DrawEmitter(ParticleEffectDescription::Emitter& emitter)
	{
		ParticleEmitterDescription& description = emitter.description;

		bool changed = DrawVector("offset", emitter.offset);

		const auto section = [&changed](const char* name, auto&& draw)
			{
				if (ImGui::TreeNode(name))
				{
					changed |= draw();
					ImGui::TreePop();
				}
			};

		section("Emission", [&] { return DrawEmission(description); });
		section("Start values", [&] { return DrawStartValues(description); });
		section("Forces", [&] { return DrawForces(description.forces); });
		section("Over life", [&]
			{
				bool curvesChanged = DrawCurve("sizeOverLife", description.sizeOverLife);
				curvesChanged |= DrawCurve("speedOverLife", description.speedOverLife);
				curvesChanged |= DrawCurve("alphaOverLife", description.alphaOverLife);
				curvesChanged |= DrawCurve("colorOverLife", description.colorOverLife);

				return curvesChanged;
			});
		section("Rendering", [&] { return DrawRendering(description); });
		section("Collision", [&] { return DrawCollision(description.collision); });

		return changed;
	}
}

void ParticleInspector::Draw(Scene& scene, Entity entity)
{
	ParticleEffectComponent* effect = scene.GetRegistry().TryGet<ParticleEffectComponent>(entity);

	if (effect == nullptr)
		return;

	const ParticleSystem& system = scene.GetParticleSystem();

	ImGui::PushID("ParticleEffect");
	ImGui::NewLine();
	ImGui::Text("Particle effect: %u particles", effect->GetParticleCount());
	ImGui::Text("Scene: %u particles, %u emitters, %zu of destroyed entities", system.GetParticleCount(), system.GetEmitterCount(), system.GetDetachedCount());

	if (ImGui::Button("Play"))
		effect->playing = true;

	ImGui::SameLine();

	if (ImGui::Button("Stop"))
		effect->playing = false;

	ImGui::SameLine();

	if (ImGui::Button("Restart"))
		effect->Restart();

	ImGui::Checkbox("destroyWhenFinished", &effect->destroyWhenFinished);

	std::vector<ParticleEffectDescription::Emitter>& emitters = effect->description.emitters;

	for (std::size_t i = 0; i < emitters.size(); i++)
	{
		ImGui::PushID(static_cast<int>(i));

		if (ImGui::TreeNode("Emitter", "Emitter %zu", i))
		{
			if (DrawEmitter(emitters[i]))
				effect->MarkChanged();

			ImGui::TreePop();
		}

		ImGui::PopID();
	}

	ImGui::PopID();
}
