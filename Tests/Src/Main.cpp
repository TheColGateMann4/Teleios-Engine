// doctest goes first, so it can include windows.h the way it needs it
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include "Error/ErrorHandler.h"

// engine exceptions don't derive from std::exception, without this a failure would not show its message
REGISTER_EXCEPTION_TRANSLATOR(const ErrorHandler::Exception& exception)
{
	return doctest::String(exception.what().c_str());
}
