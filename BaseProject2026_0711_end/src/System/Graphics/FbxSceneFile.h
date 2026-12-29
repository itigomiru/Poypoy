//---------------------------------------------------------------------------
//! @file   FbxSceneFile.h
//! @brief  Shared Assimp file reader. Lets a loading screen parse files on worker
//!         threads and hand the result to every loader that opens the same file.
//!         ASCII only.
//---------------------------------------------------------------------------
#pragma once

#include <memory>
#include <string>

namespace Assimp {
class Importer;
}

namespace FbxSceneFile {

//! @brief What the caller needs from the file (selects the Assimp post-process steps).
enum class Purpose {
    Material,    //!< materials only
    Mesh,        //!< static mesh with normals and tangents
    Skinned,     //!< skinned mesh or animation clips
};

//! @brief Read a file. Uses the prefetched result when there is one, otherwise
//!        parses it now.
//! @return importer owning the scene (GetScene() is nullptr on failure; see
//!         GetErrorString()). Treat the scene as read-only: it may be shared.
std::shared_ptr<const Assimp::Importer> Read(const std::string& path, Purpose purpose);

//! @brief Start parsing a file on a worker thread. The result is kept until Discard().
void Prefetch(const std::string& path, Purpose purpose);

//! @brief Number of prefetched files still being parsed.
unsigned PendingPrefetches();

//! @brief Free all prefetched files (waits for running parses).
void DiscardPrefetches();

}    // namespace FbxSceneFile
