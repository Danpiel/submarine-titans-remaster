#pragma once
#include <algorithm>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <mutex>
#include <thread>

// Splits work that has to be finished before the next picture between the cores of the processor
namespace Parallel {
	class Pool {
	public:
		Pool()
		{
			// The game and the renderer need a core as well
			const int32_t cores = (int32_t)std::thread::hardware_concurrency() / 2;
			const int32_t workers = (std::min)(cores, 8) - 1;
			for (int32_t i = 0; i < workers; ++i)
				std::thread([this]() { Work(); }).detach();
		}

		// Calls the function with every number below the count, returns when all of them are done
		void Run(int32_t count, const std::function<void(int32_t)>& function)
		{
			std::lock_guard<std::mutex> caller(CallerMutex);
			std::unique_lock<std::mutex> lock(Mutex);
			Function = &function;
			Next = 0;
			Count = count;
			Remaining = count;
			Started.notify_all();
			TakeParts(lock);
			Finished.wait(lock, [this]() { return Remaining == 0; });
			Function = nullptr;
		}

	private:
		void Work()
		{
			std::unique_lock<std::mutex> lock(Mutex);
			while (true)
			{
				Started.wait(lock, [this]() { return Next < Count; });
				TakeParts(lock);
			}
		}

		void TakeParts(std::unique_lock<std::mutex>& lock)
		{
			while (Next < Count)
			{
				const int32_t part = Next++;
				const std::function<void(int32_t)>& function = *Function;
				lock.unlock();
				function(part);
				lock.lock();
				if (--Remaining == 0)
					Finished.notify_all();
			}
		}

		std::mutex CallerMutex;
		std::mutex Mutex;
		std::condition_variable Started;
		std::condition_variable Finished;
		const std::function<void(int32_t)>* Function = nullptr;
		int32_t Next = 0;
		int32_t Count = 0;
		int32_t Remaining = 0;
	};

	inline void Run(int32_t count, const std::function<void(int32_t)>& function)
	{
		if (count <= 1)
		{
			if (count == 1)
				function(0);

			return;
		}

		// Never destroyed: its threads run until the process ends
		static Pool* pool = new Pool();
		pool->Run(count, function);
	}
}
