#ifndef OPENMW_MP_CONFIGFOLDER_HPP
#define OPENMW_MP_CONFIGFOLDER_HPP

#include <filesystem>

namespace mwmp
{
    /*
        tes3mp addition (coop 0.52): folder of the multiplayer client's own files (tes3mp-client.cfg and others).

        The client's configuration folder, unless it is OpenMW's default one: then a folder of its own (ownDefault), so
        that the files of an OpenMW installation are never touched. A folder given by --config is kept as it is.
    */
    std::filesystem::path chooseConfigFolder(const std::filesystem::path& userConfigPath,
        const std::filesystem::path& openmwDefault, const std::filesystem::path& ownDefault);

    // Same folder: same path once normalised, without a trailing separator (ignoring case on Windows), or the same
    // folder on disk
    bool isSameFolder(const std::filesystem::path& a, const std::filesystem::path& b);
}

#endif
