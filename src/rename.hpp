#pragma once
#include <ProCore.h>
#include <ProMdl.h>
#include <filesystem>
#include <string>
#include <vector>

namespace rename_tool {
namespace fs = std::filesystem;
using Text = std::wstring;
struct Model {
    ProMdl handle;
    ProMdlfileType type;
    Text name, ext;
    fs::path dir;
    Text filename() const { return name + L"." + ext; }
};
struct Entry { Model source; Text target; };
using Queue = std::vector<Entry>;
struct Error { Text message; };
void check(ProError status, const Text& action);
Model describe(ProMdl handle);
Text normalize(Text text);
Text validateName(Text value, const Model& source);
void stage(Queue& queue, const Model& source, Text value);
void commit(const Model& root, const Queue& queue, const fs::path& backups);
}
