#ifndef OPENMW_MWMP_CLIENTSETTINGS_HPP
#define OPENMW_MWMP_CLIENTSETTINGS_HPP

#include <filesystem>
#include <string>
#include <string_view>

namespace mwmp
{
    /*
        tes3mp addition (coop 0.52): settings of the multiplayer client (tes3mp-client.cfg).

        They are kept apart from OpenMW's Settings::Manager, so that OpenMW never writes them into its settings.cfg.
        Defaults come from tes3mp-client-default.cfg next to the resources folder; the player's values are saved in
        tes3mp-client.cfg of the multiplayer configuration folder:
        - the folder given by --config when there is one (several clients on one computer);
        - otherwise a folder of its own next to OpenMW's (My Games/TES3MP-0.52 on Windows), so that the settings of
          an OpenMW installation are never touched.
    */
    class ClientSettings
    {
    public:
        static void load(const std::filesystem::path& userConfigPath, const std::filesystem::path& defaultsFile);
        // Writes the player's values; false when the file could not be written
        static bool save();
        static const std::filesystem::path& filePath();
        // Folder of the multiplayer settings, also used for the other files of the multiplayer client
        static std::filesystem::path folder();

        static std::string getString(std::string_view category, std::string_view key, std::string_view fallback = {});
        static int getInt(std::string_view category, std::string_view key, int fallback);
        static float getFloat(std::string_view category, std::string_view key, float fallback);
        static void setString(std::string_view category, std::string_view key, const std::string& value);

        // Master server of the server browser; an empty address means no master server query
        static std::string masterAddress();
        static unsigned short masterPort();

        // Verbose log: diagnostic traces written (log level 0), otherwise only the sober log (level 1 and above)
        static bool verbose();
        static void setVerbose(bool verbose);
        static int logLevel();
        // Applies the log level of the settings (or one enforced by the server) to the log and to the diagnostic tools
        static void applyLogLevel();
        static void applyLogLevel(int level);

        // NPCs greet the player with a voice line when they come close (Morrowind's behaviour, on by default)
        static bool npcGreetings();
        static void setNpcGreetings(bool enabled);

        // The frames of the allies also show their permanent effects: abilities (race, birthsign...) and worn items of
        // constant effect (off by default)
        static bool allyPermanentEffects();
        static void setAllyPermanentEffects(bool enabled);
    };
}

#endif
