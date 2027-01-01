#include "Graphics/Core/ReleaseThread.h"

#include <doctest/doctest.h>

#include <atomic>
#include <chrono>

namespace
{
	// counts releases instead of freeing anything
	class CountedObject : public IUnknown
	{
	public:
		CountedObject(std::atomic<int>& releases)
			:
			m_releases(releases)
		{

		}

		HRESULT __stdcall QueryInterface(const IID&, void**) override
		{
			return E_NOINTERFACE;
		}

		ULONG __stdcall AddRef() override
		{
			return 2;
		}

		ULONG __stdcall Release() override
		{
			std::this_thread::sleep_for(std::chrono::microseconds(100));
			m_thread = std::this_thread::get_id();
			m_releases++;

			return 0;
		}

		std::thread::id m_thread;

	private:
		std::atomic<int>& m_releases;
	};
}

TEST_SUITE("ReleaseThread")
{
	TEST_CASE("Objects are released once, on another thread")
	{
		std::atomic<int> releases = 0;
		CountedObject object(releases);

		ReleaseThread thread;
		CHECK(thread.GetPendingCount() == 0);
		thread.WaitUntilEmpty();

		for (int i = 0; i < 100; i++)
		{
			Microsoft::WRL::ComPtr<IUnknown> reference;
			reference.Attach(&object);
			thread.Add(std::move(reference));
		}

		thread.WaitUntilEmpty();

		CHECK(releases == 100);
		CHECK(thread.GetPendingCount() == 0);
		CHECK(object.m_thread != std::this_thread::get_id());
	}

	TEST_CASE("Destroying the thread releases what waits")
	{
		std::atomic<int> releases = 0;
		CountedObject object(releases);

		{
			ReleaseThread thread;

			for (int i = 0; i < 100; i++)
			{
				Microsoft::WRL::ComPtr<IUnknown> reference;
				reference.Attach(&object);
				thread.Add(std::move(reference));
			}
		}

		CHECK(releases == 100);
	}
}
