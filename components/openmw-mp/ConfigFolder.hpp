#ifndef OPENMW_MP_CONFIGFOLDER_HPP
#define OPENMW_MP_CONFIGFOLDER_HPP

#include <filesystem>
#include <string>
#include <vector>

namespace mwmp
{
    // Name of the user folder of our applications (My Games\TES3MP-0.52 on Windows), and of OpenMW's
#if defined(_WIN32) || defined(__WINDOWS__)
    constexpr auto sOwnFolderName = "TES3MP-0.52";
    constexpr auto sOpenMWFolderName = "OpenMW";
#else
    constexpr auto sOwnFolderName = "tes3mp-0.52";
    constexpr auto sOpenMWFolderName = "openmw";
#endif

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

    // Documents folder holding My Games on Windows: the one given by the TES3MP_DOCUMENTS_DIR environment variable
    // when set (a separate profile, for tests), otherwise the system's
    std::filesystem::path documentsFolder(const std::filesystem::path& systemDocuments);

    /*
        tes3mp addition (coop 0.52): first launch of our applications in their own user folder.

        When the folder about to be read is our default user folder (ownDefault) and it holds no settings.cfg yet, the
        player's files of OpenMW (settings.cfg, openmw.cfg, launcher.cfg, input_v3.xml) are copied there once; each then
        lives on its own. OpenMW's folder is only read, and the copied openmw.cfg does not lead back to it for what our
        applications write (ownConfigText). A folder given by --config is never seeded. Returns the files
        copied.
    */
    std::vector<std::filesystem::path> seedConfigFolder(const std::filesystem::path& folder,
        const std::filesystem::path& ownDefault, const std::filesystem::path& openmwDefault);

    /*
        The text of a player's openmw.cfg of OpenMW (found in openmwDefault), made ours: without the lines that would have
        our applications write in OpenMW's folders (config, user-data) or use its resources, with its mod folders (data,
        data-local) given by a full path.
    */
    std::string ownConfigText(const std::string& text, const std::filesystem::path& openmwDefault);

    // Same, with OpenMW's default user folder, and the copied files logged
    void seedConfigFolder(const std::filesystem::path& folder, const std::filesystem::path& ownDefault, bool quiet);

    /*
        tes3mp addition (coop 0.52): folders given by --config, read even without an openmw.cfg next to the executable
        (a dedicated server needs none). OpenMW would stop there, with the defaults of its user folder: a server
        launched that way would start public and without its password.

        Called when neither the local nor the global openmw.cfg was found. With folders given by --config, the local
        path stands as the root of the active paths when none is there yet, and true is returned: the root is then an
        empty configuration. Without them, nothing changes.
    */
    bool readConfigDirsWithoutRoot(bool hasConfigDirs, std::vector<std::filesystem::path>& activeConfigPaths,
        const std::filesystem::path& localPath);
}

#endif
