#ifndef OPENMW_MWMP_MAPSYNC_HPP
#define OPENMW_MWMP_MAPSYNC_HPP

#include <map>
#include <string>

namespace MWRender
{
    class LocalMap;
}

namespace MWWorld
{
    class CellStore;
}

namespace mwmp
{
    // What a saved game keeps of the player's maps, besides the explored world map: the explored parts of the local maps
    // (fog of war), the notes of the player and the places marked on the world map (visited, or shown by ShowMap and
    // FillMap). They belong to each character, whether the exploration of the world map is shared or not, and the server
    // keeps them.
    // Server side: files/tes3mp/core-scripts/scripts/playerMaps.lua, on the coop channel "coop.map":
    //   client -> server: "get", once logged in; "put" then one line per changed entry
    //   server -> client: "data" then one line per entry, as many times as needed, then "end"
    // A line is "<key>\t<value>", an empty value removes the entry. The server doesn't read the values. Keys:
    //   f:<cell>#<n>  explored parts of the local map of a cell, n-th group
    //   n:<cell>#<n>  notes of a cell, n-th group
    //   p:            places of the world map
    class MapSync
    {
    public:
        static constexpr const char* Channel = "coop.map";

        // Every frame in the game: asks for the maps, then sends what changed every few seconds
        static void update();

        // The player leaves the server: sends what changed since the last time
        static void finalCapture();

        // Back to the main menu: nothing of this character is kept
        static void reset();

        // The local map of this cell has just been made, or made again (LocalMap::requestMap)
        static void onMapRequested(MWRender::LocalMap& map, const MWWorld::CellStore& cell);

        // The cell is left, its local map is still there (LocalMap::removeCell)
        static void onCellRemoved(const MWRender::LocalMap& map, const MWWorld::CellStore& cell);

        // A place was marked on the world map (WindowManager::addVisitedLocation)
        static void onPlaceShown(int cellX, int cellY);

    private:
        using Entries = std::map<std::string, std::string>;

        static void onReceived(const std::string& sender, const std::string& payload);
        static void restore();
        static void capture();
        static void captureFog(const MWRender::LocalMap& map, const MWWorld::CellStore& cell, Entries& entries);
        static void captureNotes(Entries& entries);
        static void restoreNotes();

        static const bool sRegistered;
    };
}

#endif
