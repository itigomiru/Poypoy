//---------------------------------------------------------------------------
//! @file   FbxSceneFile.cpp
//! @brief  Shared Assimp file reader. See FbxSceneFile.h. ASCII only.
//---------------------------------------------------------------------------
#include "System/Graphics/FbxSceneFile.h"

#include <assimp/Importer.hpp>
#include <assimp/postprocess.h>
#include <assimp/scene.h>

#include <cctype>
#include <chrono>
#include <future>
#include <unordered_map>

namespace FbxSceneFile {

namespace {

using ImporterPtr = std::shared_ptr<const Assimp::Importer>;

std::unordered_map<std::string, std::shared_future<ImporterPtr>> g_prefetch;    // main thread only

//! @brief Case-insensitive key (Windows paths), one per purpose.
std::string makeKey(const std::string& path, Purpose purpose)
{
    std::string key = path;
    for(char& c : key) c = (c == '\\') ? '/' : (char)std::tolower((unsigned char)c);
    return key + "|" + std::to_string((int)purpose);
}

//! @brief Parse a file. Touches no shared state: safe on worker threads.
ImporterPtr parse(const std::string& path, Purpose purpose)
{
    unsigned flags = aiProcess_ValidateDataStructure;
    if(purpose != Purpose::Material)
        flags |= aiProcess_Triangulate;
    if(purpose == Purpose::Mesh)
        flags |= aiProcess_GenNormals | aiProcess_CalcTangentSpace;

    auto importer = std::make_shared<Assimp::Importer>();
    importer->ReadFile(path.c_str(), flags);
    return importer;
}

}    // namespace

ImporterPtr Read(const std::string& path, Purpose purpose)
{
    const auto it = g_prefetch.find(makeKey(path, purpose));
    return it != g_prefetch.end() ? it->second.get() : parse(path, purpose);
}

void Prefetch(const std::string& path, Purpose purpose)
{
    const std::string key = makeKey(path, purpose);
    if(g_prefetch.count(key) == 0)
        g_prefetch[key] = std::async(std::launch::async, parse, path, purpose).share();
}

unsigned PendingPrefetches()
{
    unsigned count = 0;
    for(const auto& file : g_prefetch) {
        if(file.second.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
            ++count;
    }
    return count;
}

void DiscardPrefetches()
{
    g_prefetch.clear();    // a std::async future waits for its thread here
}

}    // namespace FbxSceneFile
