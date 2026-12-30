#include "NetworkSampleChecks.h"

#include "NetworkSampleCheckTools.h"
#include "Error/ErrorHandler.h"

int RunNetworkSampleChecks(const std::string& filter, const std::function<void(std::string_view)>& print)
{
	std::vector<NetworkSampleCheckCase> checks;
	AddNetworkSampleConnectionChecks(checks);
	AddNetworkSampleSceneChecks(checks);
	AddNetworkSamplePeerChecks(checks);

	unsigned int passed = 0;
	unsigned int failed = 0;

	for (const NetworkSampleCheckCase& check : checks)
	{
		if (std::string_view(check.name).find(filter) == std::string_view::npos)
			continue;

		NetworkSampleCheck context;
		std::string reason;
		const std::chrono::steady_clock::time_point start = std::chrono::steady_clock::now();

		try
		{
			check.pFunction(context);
			context.RequireNoErrors();
		}
		catch (ErrorHandler::Exception& exception)
		{
			reason = exception.what();
		}
		catch (std::exception& exception)
		{
			reason = exception.what();
		}

		const long long milliseconds = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count();

		if (reason.empty())
		{
			passed++;
			print("PASS " + std::string(check.name) + " (" + std::to_string(milliseconds) + " ms)");
		}
		else
		{
			failed++;
			print("FAIL " + std::string(check.name) + ": " + reason + context.GetLogTails());
		}
	}

	print(std::to_string(passed) + " checks passed, " + std::to_string(failed) + " failed");

	if (passed + failed == 0)
	{
		print("no check has a name with: " + filter);
		return EXIT_FAILURE;
	}

	return failed == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
