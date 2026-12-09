// -- includes -----
#include "PathUtils.h"

#include <algorithm>
#include "StringUtils.h"

#include <assert.h>
#include <filesystem>

#if defined WIN32 || defined _WIN32 || defined WINCE
#include <windows.h>
#else
#include <sys/time.h>
#include <sys/types.h>
#include <sys/stat.h>

#include <dirent.h>
#include <time.h>
#include <unistd.h>
#endif

#if defined(__APPLE__)
#include <mach-o/dyld.h>

#include <vector>
#endif

// The two folder names that differ per application, set by the target that compiles this file
#if !defined(MIKAN_PROJECTS_FOLDER_NAME) || !defined(MIKAN_FONT_FOLDER_NAME)
#error "Define MIKAN_PROJECTS_FOLDER_NAME and MIKAN_FONT_FOLDER_NAME for the target compiling PathUtils.cpp"
#endif

// -- public methods -----
namespace PathUtils
{
void addDllSearchDirectory(const std::filesystem::path& dllPath)
{
#if defined WIN32 || defined _WIN32 || defined WINCE
	HMODULE hKernel32= GetModuleHandle("kernel32.dll");

	if (hKernel32 != NULL)
	{
		typedef DLL_DIRECTORY_COOKIE(WINAPI * AddDllDirectoryFunc)(PCWSTR);
		AddDllDirectoryFunc addDllDirectory= (AddDllDirectoryFunc)GetProcAddress(hKernel32, "AddDllDirectory");

		if (addDllDirectory != NULL)
		{
			const std::wstring wideDllPath= StringUtils::convertUTF8StringToWString(dllPath.string());

			addDllDirectory(wideDllPath.c_str());
		}
	}
#endif
}

std::filesystem::path getModulePath()
{
	std::filesystem::path moduleFilePath;

#if defined WIN32 || defined _WIN32 || defined WINCE
	char result[MAX_PATH];

	GetModuleFileName(NULL, result, MAX_PATH);
	moduleFilePath= std::filesystem::path(result);
#elif defined(__APPLE__)
	// The first call reports the size the path needs
	uint32_t pathSize= 0;
	_NSGetExecutablePath(nullptr, &pathSize);
	std::vector<char> pathBuffer(pathSize);
	if (_NSGetExecutablePath(pathBuffer.data(), &pathSize) == 0)
	{
		moduleFilePath= std::filesystem::canonical(pathBuffer.data());
	}
#else
	moduleFilePath= std::filesystem::canonical("/proc/self/exe");
#endif

	return moduleFilePath.parent_path();
}

#if defined(__APPLE__)
// The Contents folder of the application bundle the executable is in, or an empty path for
// an executable outside a bundle
static std::filesystem::path getBundleContentsDirectory()
{
	// <name>.app/Contents/MacOS/<executable>
	const std::filesystem::path programsDir= getModulePath();
	const std::filesystem::path contentsDir= programsDir.parent_path();
	if (programsDir.filename() != "MacOS" || contentsDir.filename() != "Contents"
		|| contentsDir.parent_path().extension() != ".app")
	{
		return std::filesystem::path();
	}

	return contentsDir;
}
#endif

std::filesystem::path getLibraryDirectory()
{
#if defined(__APPLE__)
	const std::filesystem::path contentsDir= getBundleContentsDirectory();
	if (!contentsDir.empty())
	{
		// An installed bundle holds its libraries. A bundle in a build tree holds none, and
		// its libraries are in the folder the bundle itself is in.
		const std::filesystem::path frameworksDir= contentsDir / "Frameworks";
		std::error_code errorCode;
		for (std::filesystem::directory_iterator it(frameworksDir, errorCode);
			 !errorCode && it != std::filesystem::directory_iterator(); it.increment(errorCode))
		{
			if (it->path().extension() == ".dylib")
				return frameworksDir;
		}

		return contentsDir.parent_path().parent_path();
	}
#endif

	return getModulePath();
}

std::filesystem::path getResourceDirectory()
{
#if defined(__APPLE__)
	// An installed bundle carries its resources, and is started from any working directory.
	// A bundle in a build tree carries none, and reads the checkout it is started from.
	const std::filesystem::path contentsDir= getBundleContentsDirectory();
	if (!contentsDir.empty())
	{
		const std::filesystem::path bundledDir= contentsDir / "Resources" / "resources";
		std::error_code errorCode;
		if (std::filesystem::is_directory(bundledDir, errorCode))
			return bundledDir;
	}
#endif

	std::filesystem::path resourceDir= std::filesystem::current_path();
	resourceDir/= std::string("resources");

	return resourceDir;
}

std::filesystem::path getFontPath(const std::string& fontName)
{
	const std::string fileFilename= fontName + ".ttf";

	return getResourceDirectory() / MIKAN_FONT_FOLDER_NAME / fileFilename;
}

std::filesystem::path makeAbsoluteResourceFilePath(const std::filesystem::path& relative_path)
{
	if (relative_path.is_absolute())
		return relative_path;

	std::filesystem::path full_path(getResourceDirectory());
	full_path/= relative_path;

	return full_path;
}

std::filesystem::path getHomeDirectory()
{
	std::filesystem::path home_dir;

#if defined WIN32 || defined _WIN32 || defined WINCE
	size_t homedir_buffer_req_size;
	char homedir_buffer[512];
	getenv_s(&homedir_buffer_req_size, homedir_buffer, "APPDATA");
	assert(homedir_buffer_req_size <= sizeof(homedir_buffer));
	home_dir= homedir_buffer;
#else
	// if run as root, use system-wide data directory
	if (geteuid() == 0)
	{
		home_dir= "/etc/";
	}
	else
	{
		home_dir= getenv("HOME");
#if defined(__APPLE__)
		// Where macOS keeps what an application writes for itself
		home_dir/= "Library";
		home_dir/= "Application Support";
#endif
	}
#endif
	return home_dir;
}

std::filesystem::path getLocalDataDirectory()
{
	std::filesystem::path local_dir;

#if defined WIN32 || defined _WIN32 || defined WINCE
	size_t buffer_req_size= 0;
	char buffer[512];
	getenv_s(&buffer_req_size, buffer, "LOCALAPPDATA");
	assert(buffer_req_size <= sizeof(buffer));
	local_dir= buffer;

	// A machine with no LOCALAPPDATA is not one this runs on, but falling back
	// to the roaming location beats returning an empty path to a caller about
	// to create directories under it.
	if (local_dir.empty())
		local_dir= getHomeDirectory();
#else
	const char* xdgCacheHome= getenv("XDG_CACHE_HOME");
	if (xdgCacheHome != nullptr && xdgCacheHome[0] != '\0')
	{
		local_dir= xdgCacheHome;
	}
	else
	{
#if defined(__APPLE__)
		const char* homedir= getenv("HOME");
		local_dir= homedir != nullptr ? homedir : "/";
		local_dir/= "Library";
		local_dir/= "Caches";
#else
		local_dir= getHomeDirectory() / ".cache";
#endif
	}
#endif
	return local_dir;
}

// Static variable to track the current project directory
static std::filesystem::path g_projectDirectory;

std::filesystem::path getProjectDirectory() { return g_projectDirectory; }

void setProjectDirectory(const std::filesystem::path& projectDir) { g_projectDirectory= projectDir; }

std::filesystem::path getProjectsRootDirectory()
{
	std::filesystem::path projectsRoot;

#if defined WIN32 || defined _WIN32 || defined WINCE
	size_t homedir_buffer_req_size;
	char homedir_buffer[512];
	getenv_s(&homedir_buffer_req_size, homedir_buffer, "USERPROFILE");
	assert(homedir_buffer_req_size <= sizeof(homedir_buffer));
	projectsRoot= homedir_buffer;
	projectsRoot/= "Documents";
#else
	const char* homedir= getenv("HOME");
	if (homedir)
	{
		projectsRoot= homedir;
	}
	else
	{
		projectsRoot= "/";
	}
#if defined(__APPLE__)
	// The user's documents, as on Windows
	projectsRoot/= "Documents";
#endif
#endif
	projectsRoot/= MIKAN_PROJECTS_FOLDER_NAME;

	// Create the directory if it doesn't exist
	if (!std::filesystem::exists(projectsRoot))
	{
		std::filesystem::create_directories(projectsRoot);
	}

	return projectsRoot;
}

std::string makeStoredProjectPath(const std::filesystem::path& assetPath)
{
	std::filesystem::path storedPath= assetPath.lexically_normal();

	const std::filesystem::path projectDirectory= getProjectDirectory().lexically_normal();
	if (!projectDirectory.empty())
	{
		const std::filesystem::path relativePath= storedPath.lexically_relative(projectDirectory);
		if (!relativePath.empty() && relativePath.begin()->string() != "..")
		{
			storedPath= relativePath;
		}
	}

	std::string universalPath= storedPath.string();
	std::replace(universalPath.begin(), universalPath.end(), '\\', '/');

	return universalPath;
}

std::filesystem::path resolveProjectResource(const std::filesystem::path& path)
{
	if (!path.empty())
	{
		if (path.is_absolute())
		{
			if (std::filesystem::exists(path))
			{
				return path;
			}
		}
		else
		{
			// Check project folder first
			if (!g_projectDirectory.empty())
			{
				std::filesystem::path projectResourcePath= g_projectDirectory / path;
				if (std::filesystem::exists(projectResourcePath))
				{
					return projectResourcePath;
				}
			}

			// Fall	back to app resource folder
			std::filesystem::path appResourcePath= getResourceDirectory() / path;
			if (std::filesystem::exists(appResourcePath))
			{
				return appResourcePath;
			}
		}
	}

	return std::filesystem::path();
}

std::filesystem::path findRelocatedProjectResource(const std::filesystem::path& path)
{
	if (!path.is_absolute() || std::filesystem::exists(path))
	{
		return std::filesystem::path();
	}

	const std::filesystem::path relativePath= path.relative_path();
	std::vector<std::filesystem::path> segments(relativePath.begin(), relativePath.end());

	// Longest trailing part first, so the match keeps as much of the original layout as it can
	for (size_t firstSegment= 0; firstSegment < segments.size(); ++firstSegment)
	{
		std::filesystem::path candidate;
		for (size_t segment= firstSegment; segment < segments.size(); ++segment)
		{
			candidate/= segments[segment];
		}

		if (!candidate.empty() && !resolveProjectResource(candidate).empty())
		{
			return candidate;
		}
	}

	return std::filesystem::path();
}

std::vector<std::string> listFilenamesInDirectory(const std::filesystem::path& path,
												  const std::string& extension_filter)
{
	std::vector<std::string> filenames;

	for (auto const& dir_entry : std::filesystem::directory_iterator{path})
	{
		if (dir_entry.is_regular_file())
		{
			const std::filesystem::path& filename= dir_entry.path().filename();

			if (extension_filter.empty() || filename.extension() == extension_filter)
			{
				filenames.push_back(filename.string());
			}
		}
	}

	return filenames;
}

std::vector<std::string> listDirectoriesInDirectory(const std::filesystem::path& path)
{
	std::vector<std::string> dirnames;

	for (auto const& dir_entry : std::filesystem::directory_iterator{path})
	{
		if (dir_entry.is_directory())
		{
			const std::filesystem::path& filename= dir_entry.path().filename();

			dirnames.push_back(filename.string());
		}
	}

	return dirnames;
}

std::vector<std::string> listVolumes()
{
	std::vector<std::string> result;

#if defined WIN32 || defined _WIN32 || defined WINCE
	char szLogicalDrives[MAX_PATH]= {0};
	DWORD dwResult= GetLogicalDriveStringsA(MAX_PATH, szLogicalDrives);
	if (dwResult > 0 && dwResult <= MAX_PATH)
	{
		char* szSingleDrive= szLogicalDrives;
		while (*szSingleDrive)
		{
			result.push_back(szSingleDrive);

			// get the next drive
			szSingleDrive+= strlen(szSingleDrive) + 1;
		}
	}
#else
	// TODO: Just list the root directory for now unix systems
	result.push_back("/");
#endif

	return result;
}

std::string makeTimestampedFileName(const std::string& prefix, const std::string& suffix)
{
	time_t t= time(0);
	struct tm* now= localtime(&t);

	char dateTimeString[128];
	strftime(dateTimeString, 80, "%Y_%m_%d_%H_%M_%S", now);

	return StringUtils::stringify(prefix, "_", dateTimeString, suffix);
}

std::filesystem::path makeTimestampedFilePath(const std::filesystem::path& parentDir, const std::string& prefix,
											  const std::string& suffix)
{
	const std::string filename= makeTimestampedFileName(prefix, suffix);

	std::filesystem::path result= parentDir;
	result/= filename;

	return result;
}

std::string createTrimmedPathString(const std::filesystem::path& path, const size_t maxLength)
{
	const std::string pathString= path.string();

	if (pathString.length() > maxLength)
	{
		return "..." + pathString.substr(pathString.length() - maxLength);
	}
	else
	{
		return pathString;
	}
}
}; // namespace PathUtils