#ifndef TES3MP_HOST_CLI_LOCAL_HPP
#define TES3MP_HOST_CLI_LOCAL_HPP

#include <components/openmw-mp/Control/Backup.hpp>

#include <filesystem>
#include <string>

namespace Files
{
    struct ConfigurationManager;
}

// What is done with the files of the server, whether it runs or not
namespace host
{
    // The folder of the scripts and the data of the server, read in its settings
    std::filesystem::path findHome(const Files::ConfigurationManager& configuration);

    // Both throw if the server is running
    std::string backUpStopped(const std::filesystem::path& home, mwmp::control::BackupKind kind);
    std::string restoreStopped(const std::filesystem::path& home, const std::string& backup);
}

#endif
