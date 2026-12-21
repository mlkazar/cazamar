#define FDB_API_VERSION 730
#include <foundationdb/fdb_c.h>
#include <cstring>
#include <iostream>
#include <map>
#include <memory>
#include <thread>
#include <vector>
#include <functional>

class MapData;

// Database format:
// Map database key: map-<mapid> --> json {name=<name>}

// This represent the basic file holding all the keys
class MapDb {
    // Not sure what goes here
    FDBDatabase *_dbp;

    // map IDs to MapData
    std::map<std::string, MapData *> _maps;

    // reference to network thread
    std::thread *_netThreadp;

    uint32_t _maxId;    // max seen

public:
    MapDb();

    int32_t init();

    void setMaxId(uint32_t maxId) {
        _maxId = maxId;
    }

    void mapDump();

    std::string allocMapId();

    int32_t addMap(std::string mapName, bool doCreate, MapData **datapp);
};

// The module that turns mapping info into database entries.
// A map has a name, which can change, and a mapId which is fixed
// since creation and is used to create database keys.
//
// The key for a new map is "map.<mapId>" and contains the map name.
//
// The key for a point on a map is "point.<mapId>.<descrId>"
class MapData {
 public:
    class DescrElement {
    public:
        std::string _text;
        std::string _imageName;
        bool _isImage;
    };

    class Descr {
    private:
        std::string _mapId;       // so we know what map this is part of
        std::string _descrId;     // part of DB key
    public:
        std::vector<DescrElement> _elts;
    };

    std::string _mapId;
    std::string _mapName;

    int32_t init(MapDb *dbp, std::string mapName, bool doCreate);

    int32_t addPoint( std::string name,
                      double lat,
                      double lng,
                      Descr **descp);
    
    int32_t updatePoint(Descr *descp);

    int32_t readPoints(std::string descrId,
                       std::function<void(std::string text,
                                          std::string imageName,
                                          bool isImage)>);
};
