// events of clips and poses given by code. None of it needs a GPU
#include "TestApplication.h"

#include "Animation/AnimationEvents.h"
#include "Animation/AnimationSets.h"
#include "Scene/Components/AnimatorComponent.h"
#include "Scene/Components/JointAttachmentComponent.h"
#include "Scene/Components/SkinComponent.h"

#include <doctest/doctest.h>

#include <map>

namespace
{
	using namespace DirectX;

	constexpr const char* fox = "Assets/Models/glTF/Fox/glTF/Fox.gltf";

	// root, child one unit along x, grandchild one unit further. "walk" moves the root, with events at both ends and in
	// the middle, "run" has one of its own, "idle" has none
	std::shared_ptr<const AnimationSet> CreateSet()
	{
		std::vector<Joint> joints(3);
		joints[0].name = "root";
		joints[1] = { "child", 0, {} };
		joints[1].bindTransform.position = { 1.0f, 0.0f, 0.0f };
		joints[2] = { "grandchild", 1, {} };
		joints[2].bindTransform.position = { 1.0f, 0.0f, 0.0f };

		std::shared_ptr<AnimationSet> set = std::make_shared<AnimationSet>();
		set->skeleton = Skeleton(std::move(joints));

		for (const char* name : { "walk", "run", "idle" })
		{
			JointTrack track;
			track.positions.times = { 0.0f, 1.0f };
			track.positions.values = { { 0.0f, 0.0f, 0.0f }, { 10.0f, 0.0f, 0.0f } };
			set->clips.push_back({ name, 1.0f, { track } });
		}

		AnimationEvents::Add(set->clips[0], { 1.0f, "end" });
		AnimationEvents::Add(set->clips[0], { 0.0f, "begin", 2.0f, "left" });
		AnimationEvents::Add(set->clips[0], { 0.5f, "middle" });
		AnimationEvents::Add(set->clips[1], { 0.25f, "run" });

		return set;
	}

	struct Player
	{
		AnimatorComponent animator{ CreateSet() };
		std::vector<std::string> fired;

		std::vector<std::string> Update(float deltaTime)
		{
			animator.Update(deltaTime);

			std::vector<std::string> names;

			for (const AnimatorComponent::FiredEvent& event : animator.GetFiredEvents())
				names.push_back(event.event->name);

			fired.insert(fired.end(), names.begin(), names.end());

			return names;
		}

		std::map<std::string, int> Count() const
		{
			std::map<std::string, int> counts;

			for (const std::string& name : fired)
				counts[name]++;

			return counts;
		}
	};

	using Names = std::vector<std::string>;
	using Counts = std::map<std::string, int>;

	float GetX(const AnimatorComponent& animator, std::size_t joint)
	{
		return XMVectorGetX(animator.GetModelMatrices().at(joint).r[3]);
	}
}

TEST_SUITE("AnimationEvents")
{
	TEST_CASE("Events fire once in each loop, also at its seam")
	{
		for (const float step : { 0.25f, 0.125f, 0.5f, 1.0f, 3.0f })
		{
			CAPTURE(step);

			Player player;
			player.animator.Play("walk");

			for (float time = 0.0f; time < 3.0f; time += step)
				player.Update(step);

			// at 0, 1 and 2 seconds, at 0.5, 1.5 and 2.5, at 1, 2 and 3. The beginning at 3 is passed by the next step
			CHECK(player.Count() == Counts{ { "begin", 3 }, { "middle", 3 }, { "end", 3 } });
		}
	}

	TEST_CASE("Events come in the order in which the times are passed")
	{
		Player player;
		player.animator.Play("walk");

		CHECK(player.Update(0.25f) == Names{ "begin" });
		CHECK(player.Update(0.25f) == Names{ "middle" });
		CHECK(player.Update(0.5f) == Names{ "end" });
		CHECK(player.Update(0.25f) == Names{ "begin" });
		CHECK(player.Update(2.0f) == Names{ "middle", "end", "begin", "middle", "end", "begin" });
		CHECK(player.Update(0.1f).empty());
		CHECK(player.animator.GetFiredEvents().empty());
	}

	TEST_CASE("Backwards, and turning around")
	{
		Player player;
		player.animator.Play("walk", 0.0f, true, -1.0f);

		CHECK(player.Update(0.25f) == Names{ "end" });
		CHECK(player.Update(0.25f) == Names{ "middle" });
		CHECK(player.Update(0.5f) == Names{ "begin" });
		CHECK(player.Update(0.25f) == Names{ "end" });

		// at 0.75 now, forwards again and back to the same place
		player.animator.SetSpeed(-1.0f);
		CHECK(player.Update(0.25f) == Names{ "end" });

		// standing exactly on an event and turning around doesn't fire it again, coming back to it does
		player.animator.SetSpeed(1.0f);
		CHECK(player.Update(0.5f) == Names{ "middle" });
		player.animator.SetSpeed(-1.0f);
		CHECK(player.Update(0.25f).empty());
		player.animator.SetSpeed(1.0f);
		CHECK(player.Update(0.25f) == Names{ "middle" });
	}

	TEST_CASE("Clips which end, stand still or are set to a time")
	{
		Player player;
		player.animator.Play("walk", 0.0f, false);

		CHECK(player.Update(5.0f) == Names{ "begin", "middle", "end" });
		CHECK(player.Update(5.0f).empty());

		// setting the time fires nothing, and from there on the events follow
		player.animator.Play("walk");
		player.animator.SetTime(0.5f);
		CHECK(player.Update(0.0f).empty());
		CHECK(player.Update(0.25f).empty());
		player.animator.SetTime(0.0f);
		CHECK(player.Update(0.25f).empty());

		player.animator.SetPaused(true);
		CHECK(player.Update(5.0f).empty());
		player.animator.SetPaused(false);

		player.animator.SetSpeed(0.0f);
		CHECK(player.Update(5.0f).empty());
		player.animator.SetSpeed(1.0f);
		CHECK(player.Update(0.25f) == Names{ "middle" });

		player.animator.Stop();
		CHECK(player.Update(5.0f).empty());
	}

	TEST_CASE("A fade hands the events over at half of its time")
	{
		Player player;
		player.animator.Play("walk");

		for (int i = 0; i < 8; i++)
			player.Update(0.125f);

		player.fired.clear();
		player.animator.Play("run", 1.0f);

		Names order;

		for (int i = 0; i < 16; i++)
			for (const std::string& name : player.Update(0.125f))
				order.push_back(name + " " + std::to_string((i + 1) * 125));

		// walk has weight 0.5 and more until 500 ms, run from there on
		CHECK(order == Names{ "begin 125", "middle 500", "run 1250" });
	}

	TEST_CASE("Layers fire with their weight")
	{
		Player player;
		player.animator.Play("idle");
		const std::size_t layer = player.animator.AddLayer("upper");
		player.animator.SetLayerWeight(layer, 0.4f);
		player.animator.PlayOnLayer(layer, "walk");

		CHECK(player.Update(0.25f).empty());

		player.animator.SetEventWeightThreshold(0.25f);
		CHECK(player.Update(0.25f) == Names{ "middle" });
		CHECK(player.animator.GetFiredEvents().front().layer == 1);
		CHECK(player.animator.GetFiredEvents().front().clip == 0);
	}

	TEST_CASE("The scene hands events to a handler, oldest entity first, and destroying is safe")
	{
		TestApplication application;
		const std::shared_ptr<const AnimationSet> set = CreateSet();

		std::vector<Entity> entities;

		for (int i = 0; i < 20; i++)
		{
			entities.push_back(application.scene.CreateEntity("animated"));
			application.scene.GetRegistry().Add<AnimatorComponent>(entities.back(), set).Play("walk");
		}

		std::vector<Entity> order;

		application.scene.SetAnimationEventHandler([&](const SceneAnimationEvent& event)
			{
				order.push_back(event.entity);
				CHECK(event.event.name == "begin");
				CHECK(event.event.number == 2.0f);
				CHECK(event.event.text == "left");

				// this one and the next, whose event is then left out
				application.scene.DestroyEntity(event.entity);
				application.scene.DestroyEntity(entities[static_cast<std::size_t>(std::ranges::find(entities, event.entity) - entities.begin() + 1)]);
				application.scene.CreateEntity("new");
			});

		application.Step(0.125f);

		std::vector<Entity> everySecond;

		for (std::size_t i = 0; i < entities.size(); i += 2)
			everySecond.push_back(entities[i]);

		CHECK(order == everySecond);
		CHECK(application.scene.GetAnimationEvents().size() == entities.size());

		application.Step(0.125f);
		CHECK(application.scene.GetAnimationEvents().empty());
	}

	TEST_CASE("Files of events")
	{
		const std::vector<AnimationEvents::ClipEvent> events = AnimationEvents::Parse(
			"# a comment\r\n\r\nWalk\t0.5\tfootstep\tnumber=2.5\ttext=left foot\r\n#0\t0.25\tother\n");

		REQUIRE(events.size() == 2);
		CHECK(events[0].clip == "Walk");
		CHECK(events[0].event.time == 0.5f);
		CHECK(events[0].event.name == "footstep");
		CHECK(events[0].event.number == 2.5f);
		CHECK(events[0].event.text == "left foot");
		CHECK(events[1].clip == "#0");

		CHECK_THROWS(AnimationEvents::Parse("Walk\t0.5\n"));
		CHECK_THROWS(AnimationEvents::Parse("Walk\tsoon\tfootstep\n"));
		CHECK_THROWS(AnimationEvents::Parse("Walk\t1\tfootstep\tcolor=red\n"));

		AnimationSet set = *CreateSet();
		set.clips[2].name = "";
		AnimationEvents::Apply(set, AnimationEvents::Parse("walk\t7\tlast\n#2\t-1\tfirst\n"));

		// times outside of the clip are moved into it
		CHECK(set.clips[0].events.back().name == "last");
		CHECK(set.clips[0].events.back().time == 1.0f);
		CHECK(set.clips[2].events.front().time == 0.0f);
		CHECK_THROWS(AnimationEvents::Apply(set, AnimationEvents::Parse("fly\t0\tname\n")));
	}

	TEST_CASE("Imported models have the events of the file beside them and those of code")
	{
		AnimationSets::AddEvent(fox, "Survey", { 0.5f, "fromCode" });

		const std::shared_ptr<const AnimationSet> set = AnimationSets::Load(fox, 0.017f);

		const auto has = [&](const char* clip, const char* name)
			{
				const std::vector<AnimationEvent>& events = set->clips[set->FindClip(clip)].events;

				return std::ranges::count(events, std::string(name), &AnimationEvent::name);
			};

		CHECK(has("Walk", "footstep") == 4);
		CHECK(has("Run", "footstep") == 4);
		CHECK(has("Survey", "fromCode") == 1);
		CHECK_THROWS(AnimationSets::AddEvent(fox, "Survey", { 0.5f, "late" }));
	}
}

TEST_SUITE("AnimationPoses")
{
	TEST_CASE("A pose given by code is blended over the clips with its weight and mask")
	{
		Player player;
		AnimatorComponent& animator = player.animator;
		animator.Play("walk");
		animator.SetPaused(true);
		animator.SetTime(0.5f);
		animator.Update(0.0f);

		std::vector<JointTransform> pose = animator.GetPose().joints;
		pose[0].position = { 1.0f, 0.0f, 0.0f };
		pose[1].position = { 3.0f, 0.0f, 0.0f };

		animator.SetPose(pose);
		animator.Update(0.0f);
		CHECK(GetX(animator, 0) == doctest::Approx(1.0f));
		CHECK(GetX(animator, 2) == doctest::Approx(5.0f));
		CHECK(animator.GetPose().joints[1].position.x == doctest::Approx(3.0f));

		animator.SetPoseWeight(0.5f);
		animator.Update(0.0f);
		CHECK(GetX(animator, 0) == doctest::Approx(3.0f));
		CHECK(GetX(animator, 1) == doctest::Approx(5.0f));

		BoneMask mask(animator.GetAnimations()->skeleton, 0.0f);
		mask.Include(animator.GetAnimations()->skeleton, "child");
		animator.SetPose(pose, 1.0f, mask);
		animator.Update(0.0f);
		CHECK(GetX(animator, 0) == doctest::Approx(5.0f));
		CHECK(GetX(animator, 1) == doctest::Approx(8.0f));

		animator.ClearPose();
		animator.Update(0.0f);
		CHECK(GetX(animator, 1) == doctest::Approx(6.0f));

		CHECK_THROWS(animator.SetPose(std::span(pose).first(2)));
		CHECK_THROWS(animator.SetPoseWeight(0.5f));
		CHECK(animator.GetState().base.clips.size() == 1);
	}

	TEST_CASE("A pose which does not change costs nothing, and hidden clips fire nothing")
	{
		Player player;
		AnimatorComponent& animator = player.animator;
		animator.Play("walk");
		animator.Update(0.1f);

		const std::vector<JointTransform> pose = animator.GetPose().joints;
		animator.SetPose(pose);
		player.Update(0.1f);

		const std::uint64_t revision = animator.GetPoseRevision();
		player.fired.clear();

		for (int i = 0; i < 20; i++)
		{
			animator.SetPose(pose);
			player.Update(0.3f);
		}

		CHECK(animator.GetPoseRevision() == revision);
		CHECK(player.fired.empty());
		// the clip went on
		CHECK(animator.GetTime() == doctest::Approx(0.2f));

		// with a mask the other joints go on and so do the events
		animator.SetPose(pose, 1.0f, BoneMask(animator.GetAnimations()->skeleton, 1.0f));
		player.Update(1.0f);
		CHECK(animator.GetPoseRevision() != revision);
		CHECK(player.fired.size() == 3);
	}

	TEST_CASE("Attachments and boxes of skins follow a pose given by code")
	{
		TestApplication application;
		const std::shared_ptr<const AnimationSet> set = CreateSet();

		const Entity root = application.scene.CreateEntity("root");
		application.scene.GetRegistry().Add<AnimatorComponent>(root, set);

		const Entity skinned = application.scene.CreateEntity("skin");
		application.scene.SetParent(skinned, root);
		SkinComponent& skin = application.scene.GetRegistry().Add<SkinComponent>(skinned);
		skin.animator = root;
		skin.palette.push_back({ 2, {} });
		skin.jointBounds.emplace_back(1.0f);

		const Entity attached = application.scene.CreateEntity("attachment");
		application.scene.SetParent(attached, root);
		JointAttachmentComponent& attachment = application.scene.GetRegistry().Add<JointAttachmentComponent>(attached);
		attachment.animator = root;
		attachment.joint = 2;

		application.Step(0.02f);

		AnimatorComponent& animator = application.scene.GetRegistry().Get<AnimatorComponent>(root);
		std::vector<JointTransform> pose = animator.GetPose().joints;
		pose[0].position = { 0.0f, 20.0f, 0.0f };
		animator.SetPose(pose);
		application.Step(0.02f);

		CHECK(application.GetTransform(attached).GetPosition().y == doctest::Approx(20.0f));
		CHECK(application.scene.GetRegistry().Get<SkinComponent>(skinned).boundingBox.max.y == doctest::Approx(21.0f));
	}
}
