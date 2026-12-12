
require "bin/setup"

--============================================================================
-- ソリューションファイル
--============================================================================
config_solution("BaseProject")
    startproject "BaseProject"		-- スタートアッププロジェクト名

	-- プリプロセッサ #define
   	defines {
	--	"_ITERATOR_DEBUG_LEVEL=0",	-- イテレーターのデバッグを高速化(他のライブラリと干渉する場合は削除)
	}

	buildoptions {
		"/permissive-",
	}
	
	-- リンカー警告抑制
	linkoptions {
	}

	filter "configurations:Debug"
	   	defines {
		}
	filter "configurations:Release"
	   	defines {
		}

	filter ""
	
--============================================================================
-- 外部のプロジェクトファイル
--============================================================================
group "OpenSource"

-----------------------------------------------------------------
-- hlslpp
-----------------------------------------------------------------
config_project("hlsl++", "StaticLib")

	local SOURCE_PATH = build_path("opensource/hlslpp")

	files
	{
		path.join(SOURCE_PATH, "include/**.h"),
		path.join(SOURCE_PATH, "include/*.natvis"),
	}

-----------------------------------------------------------------
-- ImGui
-----------------------------------------------------------------
config_project("ImGui", "StaticLib")

	characterset      "UNICODE"		-- UNICODE文字セット
   	warnings "Default"

	local SOURCE_PATH = build_path("opensource/imgui")
	local IMGUI_PATH  = build_path("opensource/imgui")

	-- 追加するソースコード
	-- *=フォルダ内 **=フォルダ内とその階層下サブフォルダ内
    files {
		path.join(SOURCE_PATH, "*.cpp"),
		path.join(SOURCE_PATH, "*.h"),
		path.join(SOURCE_PATH, "*.inl"),
		path.join(SOURCE_PATH, "include/**.natvis"),

		path.join(SOURCE_PATH, "backends/imgui_impl_dx9.*"),
		path.join(SOURCE_PATH, "backends/imgui_impl_dx11.*"),
		path.join(SOURCE_PATH, "backends/imgui_impl_win32.*"),
	}
	
	-- "" インクルードパス
	includedirs {
		SOURCE_PATH,
	}

	-- 除去するファイル
	removefiles {
	}

	-- プリプロセッサ #define
   	defines {
		"_WIN32_WINNT=0x0A00",						-- _WIN32_WINNT_WIN10 (0x0A00)
	}

	-- フォルダ分け
	vpaths {
		["ヘッダー ファイル/*"] = {
			path.join(SOURCE_PATH, "**.h"),
			path.join(SOURCE_PATH, "**.hxx"),
			path.join(SOURCE_PATH, "**.hpp"),
			path.join(SOURCE_PATH, "**.inl")
		},
		["ソース ファイル/*"] = {
			path.join(SOURCE_PATH, "**.c"),
			path.join(SOURCE_PATH, "**.cxx"),
			path.join(SOURCE_PATH, "**.cpp")
		},
	}

-----------------------------------------------------------------
-- ImGuizmo
-----------------------------------------------------------------
config_project("ImGuizmo", "StaticLib")

	local SOURCE_PATH = build_path("opensource/ImGuizmo")
	local IMGUI_PATH  = build_path("opensource/imgui")

   	warnings "Default"

	-- 追加するソースコード
	-- *=フォルダ内 **=フォルダ内とその階層下サブフォルダ内
    files {
		path.join(SOURCE_PATH, "*.c"),
		path.join(SOURCE_PATH, "*.cpp"),
		path.join(SOURCE_PATH, "*.h"),
	}
	
	-- "" インクルードパス
	includedirs {
		SOURCE_PATH,
		IMGUI_PATH,
	}

	-- 除去するファイル
	removefiles {
	}

	-- プリプロセッサ #define
   	defines {
	}

	-- フォルダ分け
	vpaths {
		["ヘッダー ファイル/*"] = {
			path.join(SOURCE_PATH, "**.h"),
			path.join(SOURCE_PATH, "**.hxx"),
			path.join(SOURCE_PATH, "**.hpp"),
			path.join(SOURCE_PATH, "**.inl")
		},
		["ソース ファイル/*"] = {
			path.join(SOURCE_PATH, "**.c"),
			path.join(SOURCE_PATH, "**.cxx"),
			path.join(SOURCE_PATH, "**.cpp")
		},
	}

-----------------------------------------------------------------
-- implot
-----------------------------------------------------------------
config_project("implot", "StaticLib")

	local SOURCE_PATH = build_path("opensource/implot")

   	warnings "Default"

	-- 追加するソースコード
	-- *=フォルダ内 **=フォルダ内とその階層下サブフォルダ内
    files {
		path.join(SOURCE_PATH, "*.c"),
		path.join(SOURCE_PATH, "*.cpp"),
		path.join(SOURCE_PATH, "*.h"),
	}
	
	-- "" インクルードパス
	includedirs {
		SOURCE_PATH,
		"opensource",
		IMGUI_PATH,
	}

	-- 除去するファイル
	removefiles {
	}

	-- プリプロセッサ #define
   	defines {
	}

	-- フォルダ分け
	vpaths {
		["ヘッダー ファイル/*"] = {
			path.join(SOURCE_PATH, "**.h"),
			path.join(SOURCE_PATH, "**.hxx"),
			path.join(SOURCE_PATH, "**.hpp"),
			path.join(SOURCE_PATH, "**.inl")
		},
		["ソース ファイル/*"] = {
			path.join(SOURCE_PATH, "**.c"),
			path.join(SOURCE_PATH, "**.cxx"),
			path.join(SOURCE_PATH, "**.cpp")
		},
	}

-----------------------------------------------------------------
-- im-neo-sequencer
-----------------------------------------------------------------
config_project("im-neo-sequencer", "StaticLib")

	local SOURCE_PATH = build_path("opensource/im-neo-sequencer")
	local IMGUI_PATH  = build_path("opensource/imgui")

   	warnings "Default"

	-- 追加するソースコード
	-- *=フォルダ内 **=フォルダ内とその階層下サブフォルダ内
    files {
		path.join(SOURCE_PATH, "*.c"),
		path.join(SOURCE_PATH, "*.cpp"),
		path.join(SOURCE_PATH, "*.h"),
	}
	
	-- "" インクルードパス
	includedirs {
		SOURCE_PATH,
		IMGUI_PATH,
	}

	-- 除去するファイル
	removefiles {
	}

	-- プリプロセッサ #define
   	defines {
	}

	-- フォルダ分け
	vpaths {
		["ヘッダー ファイル/*"] = {
			path.join(SOURCE_PATH, "**.h"),
			path.join(SOURCE_PATH, "**.hxx"),
			path.join(SOURCE_PATH, "**.hpp"),
			path.join(SOURCE_PATH, "**.inl")
		},
		["ソース ファイル/*"] = {
			path.join(SOURCE_PATH, "**.c"),
			path.join(SOURCE_PATH, "**.cxx"),
			path.join(SOURCE_PATH, "**.cpp")
		},
	}

-----------------------------------------------------------------
-- sigslot
-----------------------------------------------------------------
config_project("sigslot", "StaticLib")

	local SOURCE_PATH = build_path("opensource/sigslot/include/sigslot")

	files
	{
		path.join(SOURCE_PATH, "*.hpp"),
	}

-----------------------------------------------------------------
-- meshoptimizer
-----------------------------------------------------------------
config_project("meshoptimizer", "StaticLib")

	local SOURCE_PATH = build_path("opensource/meshoptimizer/src")

   	warnings "Default"

	-- 追加するソースコード
	-- *=フォルダ内 **=フォルダ内とその階層下サブフォルダ内
    files {
		path.join(SOURCE_PATH, "*.c"),
		path.join(SOURCE_PATH, "*.cpp"),
		path.join(SOURCE_PATH, "*.h"),
	}
	
	-- "" インクルードパス
	includedirs {
		SOURCE_PATH,
		"opensource",
	}

	-- 除去するファイル
	removefiles {
	}

	-- プリプロセッサ #define
   	defines {
	}

	-- フォルダ分け
	vpaths {
		["ヘッダー ファイル/*"] = {
			path.join(SOURCE_PATH, "**.h"),
			path.join(SOURCE_PATH, "**.hxx"),
			path.join(SOURCE_PATH, "**.hpp"),
			path.join(SOURCE_PATH, "**.inl")
		},
		["ソース ファイル/*"] = {
			path.join(SOURCE_PATH, "**.c"),
			path.join(SOURCE_PATH, "**.cxx"),
			path.join(SOURCE_PATH, "**.cpp")
		},
	}

-----------------------------------------------------------------
-- JoltPhysics
-----------------------------------------------------------------
config_project("JoltPhysics", "StaticLib")

	local SOURCE_PATH = build_path("opensource/JoltPhysics/Jolt")

   	warnings "Default"
	inlining "Auto"			-- 常にインライン展開
	optimize "Full"			-- 常に最適化

	buildoptions {
		"/Zo",	-- 最適化されたデバッグ機能の強化
	}
	
	-- 追加するソースコード
	-- *=フォルダ内 **=フォルダ内とその階層下サブフォルダ内
    files {
		path.join(SOURCE_PATH, "**.c"),
		path.join(SOURCE_PATH, "**.cpp"),
		path.join(SOURCE_PATH, "**.h"),
		path.join(SOURCE_PATH, "**.natvis"),
	}
	
	-- "" インクルードパス
	includedirs {
		SOURCE_PATH,
		build_path("opensource"),
		build_path("opensource/JoltPhysics"),
	}

	-- プリコンパイル済ヘッダー
	pchheader "Jolt.h"
	pchsource (path.join(SOURCE_PATH, "pch.cpp"))
	forceincludes "Jolt.h"

	-- 除去するファイル
	removefiles {
	}

	-- プリプロセッサ #define
   	defines {
   		"JPH_DEBUG_RENDERER=1",
	}

	-- フォルダ分け
	vpaths {
		["ヘッダー ファイル/*"] = {
			path.join(SOURCE_PATH, "**.h"),
			path.join(SOURCE_PATH, "**.hxx"),
			path.join(SOURCE_PATH, "**.hpp"),
			path.join(SOURCE_PATH, "**.inl")
		},
		["ソース ファイル/*"] = {
			path.join(SOURCE_PATH, "**.c"),
			path.join(SOURCE_PATH, "**.cxx"),
			path.join(SOURCE_PATH, "**.cpp")
		},
		["*"] = {
			path.join(SOURCE_PATH, "**.natvis")
		},
	}

-----------------------------------------------------------------
-- cereal
-----------------------------------------------------------------
config_project("cereal", "StaticLib")

	local SOURCE_PATH = build_path("opensource/cereal")

	files
	{
		path.join(SOURCE_PATH, "include/**.hpp"),
	}

--============================================================================
-- プロジェクトファイル
--============================================================================
group ""
config_project("BaseProject", "WindowedApp")

	local SOURCE_PATH = build_path("src")
	local DXLIB_PATH  = build_path("dxlib")
	local INI_PATH    = build_path("data")
	local SAMPLE_PATH = build_path("src/Sample")
	local DATA_PATH   = build_path("data")

	-- vcpkg / Assimp (FBX/OBJ/glTF loader) — dynamic x64-windows(import lib), DLLはpostbuildでコピー
	local VCPKG_INSTALL = "C:/school/tools/vcpkg/installed/x64-windows"
	local VCPKG_BIN     = "C:\\school\\tools\\vcpkg\\installed\\x64-windows\\bin"
	local ASSIMP_DLLS   = {
		"assimp-vc145-mt.dll", "kubazip.dll", "libminizip.dll", "libz.dll", "poly2tri.dll", "pugixml.dll",
	}

	debugdir  (build_path("."))	-- 実行開始時のカレントディレクトリ

--  nuget {
--		'AssimpCpp:5.0.1.6',	-- Assimp
--	}
    
	-- 追加するソースコード
	-- *=フォルダ内 **=フォルダ内とその階層下サブフォルダ内
    files {
		path.join(DXLIB_PATH, "**.h"),
		path.join(INI_PATH,   "**.ini"),

		path.join(SOURCE_PATH, "**.h"),
		path.join(SOURCE_PATH, "**.inl"),
		path.join(SOURCE_PATH, "**.cpp"),

		path.join(DATA_PATH, "**.h"),
		path.join(DATA_PATH, "**.fx"),
		path.join(DATA_PATH, "**.hlsl"),
		path.join(DATA_PATH, "**.hlsli"),
	}
	
	-- "" インクルードパス
	includedirs {
		SOURCE_PATH,
		DXLIB_PATH,				-- DXライブラリ Effekseer
		IMGUI_PATH,				-- ImGui
		build_path("opensource"),			-- オープンソース
		build_path("opensource/cereal/include"),
		build_path("opensource/JoltPhysics"),
		SAMPLE_PATH,
		VCPKG_INSTALL .. "/include",	-- Assimp
		
	}

	-- ライブラリディレクトリ
	libdirs {
		DXLIB_PATH,					-- DXライブラリ Effekseer
		VCPKG_INSTALL .. "/lib",	-- Assimp
	}

	-- 依存ライブラリ・プロジェクト
	links {
	}

	-- プリプロセッサ #define
   	defines {
	--	"_CRT_SECURE_NO_WARNINGS",
		"_DISABLE_EXTENDED_ALIGNED_STORAGE",
	--	"USE_JOLT_PHYSICS",		// Jolt scaffold compiles, but headless query test --jolt-probe shows no hits (see findings) => keep OFF until fixed
   		"JPH_DEBUG_RENDERER=1",
   		"_SILENCE_CXX23_ALIGNED_STORAGE_DEPRECATION_WARNING",
	}

	-- プリコンパイル済ヘッダー
	pchheader "Precompile.h"
	pchsource (path.join(SOURCE_PATH, "Precompile.cpp"))
	forceincludes "Precompile.h"

	-- フォルダ分け
	vpaths {
		["ファイル/*"] = {
			path.join(SOURCE_PATH, "**.h"),
			path.join(SOURCE_PATH, "**.hxx"),
			path.join(SOURCE_PATH, "**.hpp"),
			path.join(SOURCE_PATH, "**.inl"),
			path.join(SOURCE_PATH, "**.c"),
			path.join(SOURCE_PATH, "**.cxx"),
			path.join(SOURCE_PATH, "**.cpp"),
		},
		["シェーダー ファイル/*"] = {
			path.join(DATA_PATH, "**.h"),
			path.join(DATA_PATH, "**.fx"),
			path.join(DATA_PATH, "**.hlsl"),
			path.join(DATA_PATH, "**.hlsli"),
		},
		["ini ファイル/*"] = {
			path.join(INI_PATH, "**.ini"),
		},
	}

	links {
		"ImGui",
		"ImGuizmo",
		"implot",
		"im-neo-sequencer",
		"JoltPhysics",
		"meshoptimizer",
		"assimp-vc145-mt",
	}

	-- Assimp および推移依存 DLL を exe の横へコピー (実行時に必要)
	for _, d in ipairs(ASSIMP_DLLS) do
		postbuildcommands { "copy /Y \"" .. VCPKG_BIN .. "\\" .. d .. "\" \"%{cfg.targetdir}\\" .. d .. "\"" }
	end
