#pragma once
#include "Includes/CppIncludes.h"
#include "Macros/ErrorMacros.h"

#include <coroutine>
#include <exception>
#include <utility>

struct WaitForNextFrame
{
};

struct WaitForSeconds
{
	float seconds = 0.0f;
};

struct WaitForSecondsRealtime
{
	float seconds = 0.0f;
};

struct WaitForFixedUpdate
{
};

struct WaitForEndOfFrame
{
};

struct WaitUntil
{
	std::move_only_function<bool()> predicate;
};

struct WaitWhile
{
	std::move_only_function<bool()> predicate;
};

class Coroutine
{
public:
	enum class WaitType
	{
		None,
		NextFrame,
		Seconds,
		SecondsRealtime,
		FixedUpdate,
		EndOfFrame,
		Until,
		While,
		Child
	};

	struct promise_type
	{
		struct ChildAwaiter
		{
			promise_type* pPromise = nullptr;

			bool await_ready() const noexcept
			{
				return false;
			}

			void await_suspend(std::coroutine_handle<>) const noexcept
			{
			}

			void await_resume() const
			{
				if (pPromise != nullptr && pPromise->childException)
					std::rethrow_exception(std::exchange(pPromise->childException, nullptr));
			}
		};

		promise_type() = default;
		promise_type(const promise_type&) = delete;
		promise_type& operator=(const promise_type&) = delete;
		~promise_type();

		Coroutine get_return_object();

		std::suspend_always initial_suspend() noexcept
		{
			return {};
		}

		std::suspend_always final_suspend() noexcept
		{
			return {};
		}

		void return_void() noexcept
		{
		}

		void unhandled_exception() noexcept
		{
			exception = std::current_exception();
		}

		std::suspend_always await_transform(WaitForNextFrame) noexcept
		{
			waitType = WaitType::NextFrame;
			remaining = 0.0f;
			predicate = {};
			return {};
		}

		std::suspend_always await_transform(WaitForSeconds wait)
		{
			THROW_INTERNAL_ERROR_IF("WaitForSeconds duration must be finite", !std::isfinite(wait.seconds));

			waitType = WaitType::Seconds;
			remaining = wait.seconds < 0.0f ? 0.0f : wait.seconds;
			predicate = {};
			return {};
		}

		std::suspend_always await_transform(WaitForSecondsRealtime wait)
		{
			THROW_INTERNAL_ERROR_IF("WaitForSecondsRealtime duration must be finite", !std::isfinite(wait.seconds));

			waitType = WaitType::SecondsRealtime;
			remaining = wait.seconds < 0.0f ? 0.0f : wait.seconds;
			predicate = {};
			return {};
		}

		std::suspend_always await_transform(WaitForFixedUpdate) noexcept
		{
			waitType = WaitType::FixedUpdate;
			remaining = 0.0f;
			predicate = {};
			return {};
		}

		std::suspend_always await_transform(WaitForEndOfFrame) noexcept
		{
			waitType = WaitType::EndOfFrame;
			remaining = 0.0f;
			predicate = {};
			return {};
		}

		std::suspend_always await_transform(WaitUntil wait)
		{
			THROW_INTERNAL_ERROR_IF("WaitUntil predicate cannot be empty", !wait.predicate);

			waitType = WaitType::Until;
			remaining = 0.0f;
			predicate = std::move(wait.predicate);
			return {};
		}

		std::suspend_always await_transform(WaitWhile wait)
		{
			THROW_INTERNAL_ERROR_IF("WaitWhile predicate cannot be empty", !wait.predicate);

			waitType = WaitType::While;
			remaining = 0.0f;
			predicate = std::move(wait.predicate);
			return {};
		}

		ChildAwaiter await_transform(Coroutine&& childCoroutine);

		WaitType waitType = WaitType::None;
		float remaining = 0.0f;
		std::move_only_function<bool()> predicate;
		std::unique_ptr<Coroutine> child;
		std::exception_ptr exception;
		std::exception_ptr childException;
	};

public:
	Coroutine() = default;

	explicit Coroutine(std::coroutine_handle<promise_type> handle) noexcept
		:
		m_handle(handle)
	{
	}

	Coroutine(const Coroutine&) = delete;
	Coroutine& operator=(const Coroutine&) = delete;

	Coroutine(Coroutine&& other) noexcept
		:
		m_handle(std::exchange(other.m_handle, nullptr))
	{
	}

	Coroutine& operator=(Coroutine&& other) noexcept
	{
		if (this != &other)
		{
			Destroy();
			m_handle = std::exchange(other.m_handle, nullptr);
		}

		return *this;
	}

	~Coroutine()
	{
		Destroy();
	}

public:
	bool IsValid() const noexcept
	{
		return m_handle != nullptr;
	}

	bool IsDone() const noexcept
	{
		return !m_handle || m_handle.done();
	}

	std::coroutine_handle<promise_type> GetHandle() const noexcept
	{
		return m_handle;
	}

	std::coroutine_handle<promise_type> Release() noexcept
	{
		return std::exchange(m_handle, nullptr);
	}

private:
	void Destroy() noexcept
	{
		if (m_handle)
		{
			m_handle.destroy();
			m_handle = nullptr;
		}
	}

private:
	std::coroutine_handle<promise_type> m_handle;
};

inline Coroutine::promise_type::~promise_type() = default;

inline Coroutine Coroutine::promise_type::get_return_object()
{
	return Coroutine{ std::coroutine_handle<promise_type>::from_promise(*this) };
}

inline Coroutine::promise_type::ChildAwaiter Coroutine::promise_type::await_transform(Coroutine&& childCoroutine)
{
	THROW_INTERNAL_ERROR_IF("Cannot co_await an invalid coroutine", !childCoroutine.IsValid());

	waitType = WaitType::Child;
	remaining = 0.0f;
	predicate = {};
	child = std::make_unique<Coroutine>(std::move(childCoroutine));
	return ChildAwaiter{ this };
}
