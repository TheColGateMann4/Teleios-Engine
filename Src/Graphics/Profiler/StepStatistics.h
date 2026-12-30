#pragma once

// times of one step over a publishing period, in milliseconds
struct StepStatistics
{
	float average = 0.0f;
	float maximum = 0.0f;

	float sum = 0.0f;
	float currentMaximum = 0.0f;

	void Add(float time)
	{
		sum += time;

		if (time > currentMaximum)
			currentMaximum = time;
	}

	void Publish(unsigned int frameCount)
	{
		average = frameCount > 0 ? sum / static_cast<float>(frameCount) : 0.0f;
		maximum = currentMaximum;

		sum = 0.0f;
		currentMaximum = 0.0f;
	}
};
