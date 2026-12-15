#pragma once

// Which build this is, stamped in at every build (cmake/PredBuildInfo.cmake)
namespace pred::BuildInfo
{
const char* Version();
const char* Build();
const char* Commit();
const char* Label();

} // namespace pred::BuildInfo
