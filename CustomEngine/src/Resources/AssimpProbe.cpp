// AssimpProbe.cpp : Assimp のリンク/バージョン確認 (暫定)
#include "Resources/AssimpProbe.h"

#include "Core/Log.h"

#include <assimp/version.h>

void ProbeAssimp() {
    Log::Info("Assimp linked OK: version %u.%u.%u.%u",
        aiGetVersionMajor(), aiGetVersionMinor(), aiGetVersionRevision(), aiGetVersionPatch());
}
