--============================================================================
-- CustomEngine : 独自3Dレンダラー基盤 (DirectX 11 / C++17)
-- premake5 (5.0 beta) 用ビルドスクリプト
-- 実行: premake5.exe vs2026 -> CustomEngine.slnx
--============================================================================

-- vcpkg (Assimp など) は C:\school\tools\vcpkg に配置 (VC145/VS2026 ビルド)
local VCPKG = "C:\\school\\tools\\vcpkg\\installed\\x64-windows"

workspace "CustomEngine"
    configurations { "Debug", "Release" }
    platforms      { "x64" }
    architecture   "x64"
    characterset   "Unicode"

project "CustomEngine"
    kind        "WindowedApp"
    language    "C++"

    targetdir   "bin"
    objdir      "obj"
    debugdir    "."            -- shader/data を相対パスで読むための基準

    files {
        "src/**.cpp",
        "src/**.h",
        "src/**.hpp",
    }

    includedirs {
        "src",
        VCPKG .. "\\include",
    }
    warnings "Extra"

    libdirs {
        VCPKG .. "\\lib",
    }

    defines {
        "UNICODE", "_UNICODE",
        "NOMINMAX", "WIN32_LEAN_AND_MEAN",
        "_CRT_SECURE_NO_WARNINGS",
    }

    links {
        "d3d11.lib",
        "dxgi.lib",
        "d3dcompiler.lib",
        "dxguid.lib",
        "windowscodecs.lib",
        "assimp-vc145-mt",
    }

    buildoptions {
        "/permissive-",
        "/EHsc",
        "/utf-8",
        "/std:c++17",
    }

    filter "configurations:Debug"
        defines { "DEBUG", "_DEBUG" }
        symbols "On"
        optimize "Off"

    filter "configurations:Release"
        defines { "NDEBUG" }
        symbols "Off"
        optimize "On"

    filter ""
