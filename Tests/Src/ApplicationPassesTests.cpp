#include "Graphics/RenderGraph/ApplicationPasses.h"
#include "Graphics/RenderGraph/RenderPass/RenderPass.h"
#include "Graphics/RenderGraph/RenderPass/Geometry/GeometryPass.h"

#include <doctest/doctest.h>

namespace
{
	class TestPass : public RenderPass
	{
	protected:
		virtual void ExecutePass(Graphics& graphics, CommandList* commandList, Scene& scene) override {}
	};

	class NoAfterGBufferPass : public TestPass
	{
	public:
		virtual void ValidateStage(RenderStage stage) const override
		{
			THROW_INTERNAL_ERROR_IF("not at this stage", stage == RenderStage::AfterGBuffer);
		}
	};

	std::vector<const RenderPass*> GetOrder(ApplicationPasses& passes, RenderStage stage)
	{
		std::vector<const RenderPass*> order;

		for (const ApplicationPasses::Entry& entry : passes.GetPasses(stage))
			order.push_back(entry.pass.get());

		return order;
	}
}

TEST_SUITE("ApplicationPasses")
{
	TEST_CASE("Passes of a stage keep the order they were added in")
	{
		ApplicationPasses passes;

		const auto first = std::make_shared<TestPass>();
		const auto second = std::make_shared<TestPass>();
		const auto third = std::make_shared<TestPass>();
		const auto other = std::make_shared<TestPass>();

		passes.Add(RenderStage::AfterOpaque, first);
		passes.Add(RenderStage::AfterPostProcess, other);
		passes.Add(RenderStage::AfterOpaque, second);
		passes.Add(RenderStage::AfterOpaque, third);

		CHECK(GetOrder(passes, RenderStage::AfterOpaque) == std::vector<const RenderPass*>{ first.get(), second.get(), third.get() });
		CHECK(GetOrder(passes, RenderStage::AfterPostProcess) == std::vector<const RenderPass*>{ other.get() });
		CHECK(GetOrder(passes, RenderStage::AfterScene).empty());

		passes.Remove(*second);

		CHECK(GetOrder(passes, RenderStage::AfterOpaque) == std::vector<const RenderPass*>{ first.get(), third.get() });
	}

	TEST_CASE("Removed passes are handed out once")
	{
		ApplicationPasses passes;
		const auto pass = std::make_shared<TestPass>();

		passes.Add(RenderStage::AfterScene, pass);
		passes.Remove(*pass);

		const std::vector<std::shared_ptr<RenderPass>> removed = passes.TakeRemoved();

		REQUIRE(removed.size() == 1);
		CHECK(removed.front() == pass);
		CHECK(passes.TakeRemoved().empty());
	}

	TEST_CASE("Calls which make no sense are refused")
	{
		ApplicationPasses passes;
		const auto pass = std::make_shared<TestPass>();

		CHECK_THROWS(passes.Add(RenderStage::AfterScene, nullptr));
		CHECK_THROWS(passes.Add(RenderStage::Count, pass));
		CHECK_THROWS(passes.Remove(*pass));
		CHECK_THROWS(passes.Add(RenderStage::AfterScene, std::make_shared<GeometryPass>()));
		CHECK_THROWS(passes.Add(RenderStage::AfterGBuffer, std::make_shared<NoAfterGBufferPass>()));

		passes.Add(RenderStage::AfterScene, pass);

		CHECK_THROWS(passes.Add(RenderStage::AfterScene, pass));
		CHECK_THROWS(passes.Add(RenderStage::AfterOpaque, pass));

		// another renderer can't take it either
		ApplicationPasses otherPasses;
		CHECK_THROWS(otherPasses.Add(RenderStage::AfterScene, pass));
	}

	TEST_CASE("Nothing is added or removed from inside of a pass")
	{
		ApplicationPasses passes;
		const auto pass = std::make_shared<TestPass>();
		const auto other = std::make_shared<TestPass>();

		passes.Add(RenderStage::AfterScene, pass);

		{
			const ApplicationPasses::Lock outer(passes);
			const ApplicationPasses::Lock inner(passes);

			CHECK_THROWS(passes.Add(RenderStage::AfterScene, other));
			CHECK_THROWS(passes.Remove(*pass));
		}

		CHECK_NOTHROW(passes.Add(RenderStage::AfterScene, other));
		CHECK_NOTHROW(passes.Remove(*pass));
	}

	TEST_CASE("A pass is added again only if it was never initialized")
	{
		ApplicationPasses passes;
		const auto pass = std::make_shared<TestPass>();

		passes.Add(RenderStage::AfterScene, pass);
		passes.Remove(*pass);
		passes.Add(RenderStage::AfterOpaque, pass);

		passes.SetInitialized(passes.GetPasses(RenderStage::AfterOpaque).front());
		passes.Remove(*pass);

		CHECK_THROWS(passes.Add(RenderStage::AfterOpaque, pass));
	}

	TEST_CASE("The number of passes is limited")
	{
		ApplicationPasses passes;

		for (size_t i = 0; i < ApplicationPasses::maxPasses; i++)
			passes.Add(RenderStage::AfterScene, std::make_shared<TestPass>());

		CHECK_THROWS(passes.Add(RenderStage::AfterOpaque, std::make_shared<TestPass>()));
	}

	TEST_CASE("Names are the class without its namespace prefix and outlive the pass")
	{
		ApplicationPasses passes;
		auto pass = std::make_shared<TestPass>();

		passes.Add(RenderStage::AfterScene, pass);

		const char* name = passes.GetPasses(RenderStage::AfterScene).front().name;

		passes.Remove(*pass);
		passes.TakeRemoved();
		pass.reset();

		CHECK(std::string(name).ends_with("TestPass"));
		CHECK_FALSE(std::string(name).starts_with("class "));
	}

	TEST_CASE("A pass has no stage resources outside of a renderer")
	{
		TestPass pass;

		CHECK_THROWS(pass.GetStageResources());
	}
}
