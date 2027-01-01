#pragma once
#include <filesystem>

// Called after the translator has closed its outputs. No game code is executed.
bool ApplyMenuHooks(const std::filesystem::path& output);
