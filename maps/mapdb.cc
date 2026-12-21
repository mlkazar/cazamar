#define FDB_API_VERSION 730
#include <arpa/inet.h>
#include <cstring>
#include <foundationdb/fdb_c.h>
#include <inttypes.h>
#include <iostream>
#include <nlohmann/json.hpp>
#include <thread>

#include "mapdb.h"

using json = nlohmann::json;

void
check(fdb_error_t err, const char* step) {
    if (err) {
        std::cerr << step << " failed: " << fdb_get_error(err) << "\n";
        std::exit(1);
    }
}

MapDb::MapDb() {
    check(fdb_select_api_version(FDB_API_VERSION), "select_api_version");
    check(fdb_setup_network(), "setup_network");

    // FoundationDB requires a dedicated background thread running its network event loop
    _netThreadp = new std::thread([]() {
        fdb_error_t error;
        error = fdb_run_network();
        if (error) {
            std::cerr <<  "fdb_run_network failed: " << fdb_get_error(error) << "\n";
            std::exit(1);
        } else {
            std::cerr << "fdb run network returned without error!\n";
        }
    });

    // initialize variables that can be changed before or after init.
    _maxId = 0;

    _dbp = nullptr;
    check(fdb_create_database(nullptr, &_dbp), "create_database");
}

// bytes is count of # of bytes of value to use.  Result is twice as
// many bytes since it's in hex.
std::string
hexToString(uint64_t value, uint32_t nbytes) {
    static const char *cvt = "0123456789ABCDEF";
    uint32_t i;
    std::string result;
    for(i=0;i<nbytes;i++) {
        uint8_t byte;
        byte = value >> ((nbytes - i - 1) * 8);
        result.append(1, cvt[byte >> 4]);
        result.append(1, cvt[byte & 0xF]);
    }

    return result;
}

uint64_t
stringToHex(std::string str) {
    uint64_t result = 0;
    uint32_t slen = str.size();
    uint8_t *sdatap = (uint8_t *) str.data();
    uint32_t i;

    for(i=0;i<slen;i++) {
        result <<= 4;
        uint8_t sdata = *sdatap++;
        if (sdata <= '9')
            result += sdata - '0';
        else
            result += sdata + 10 - 'A';
    }

    return result;
}

// The contents of the database are map descriptors and point
// descriptors.  The map descriptors are keyed by mapId (64 bit
// integer, network order), and also contain a name as the value.
//
// The descriptors are keyed by mapId,descrId, 64 bit integers
// concatenated in network byte order.
//
// Values are all json strings.

int32_t
MapDb::init() {
    // scan all keys for mapName, set mapId

    int skip = 1;
    std::string searchKey{"map"};
    while(true) {
        FDBTransaction* tr = nullptr;
        check(fdb_database_create_transaction(_dbp, &tr), "create_transaction");

        FDBFuture *future = fdb_transaction_get_range
            (tr,
             (uint8_t *) searchKey.data(), searchKey.length(), 1, 1,
             (const uint8_t *) "maq", 3, 1, 1,
             100,       // limit on count returned
             0,         // target bytes (no limit)
             FDB_STREAMING_MODE_WANT_ALL,
             1,         // iteration count (ignored in want_all)
             0, 0);     // not snapshot, not reverse

        skip = 1;       // skip last returned key
        fdb_error_t error = fdb_future_block_until_ready(future);
        if (error) {
            printf("error %s\n", fdb_get_error(error));
            fdb_future_destroy(future);
            fdb_transaction_destroy(tr);
            return -1;
        }

        const FDBKeyValue *kvp;
        int count;
        fdb_bool_t more;
        error = fdb_future_get_keyvalue_array(future, &kvp, &count, &more);

        if (count == 0 && !more) {
            fdb_future_destroy(future);
            fdb_transaction_destroy(tr);
            return 0;
        }

        for(uint32_t i=0;i<count;i++) {
            // The key is the map's ID and the value is a json object
            // with one field, a name.
            std::string key = std::string((const char *) kvp[i].key, kvp[i].key_length);
            std::string value = std::string((const char *) kvp[i].value, kvp[i].value_length);
            MapData *mapDatap;

            // set search key here, so if we go around again, we continue properly.
            searchKey = key;

            if (key.size() <= 4)
                continue;
            key = key.substr(4);        // skip 'map-'

            try {
                json valueObj = json::parse(value);     // exception may come from here.
                if (valueObj.contains("name")) {
                    mapDatap = new MapData();
                    mapDatap->_mapName = valueObj["name"];
                    mapDatap->_mapId = key;
                    _maps[key] = mapDatap;

                    uint64_t binaryValue = stringToHex(key);
                    if (binaryValue > _maxId)
                        _maxId = binaryValue;
                }
            } catch (...) {
                printf("parse failed for '%s'\n",  value.c_str());
                continue;
            }
        }  // for loop over returned entries
    }  // while true
}

std::string
MapDb::allocMapId() {
    uint32_t newId = ++_maxId;
    return hexToString(newId, 4);
}

int32_t
MapDb::addMap(std::string mapName, bool doCreate, MapData **datapp) {
    MapData *datap;
    std::map<std::string, MapData *>::iterator it;
    for(it = _maps.begin(); it != _maps.end(); ++it) {
        datap = it->second;
        if (it->second->_mapName == mapName) {
            *datapp = datap;
            return 0;
        }
    }
    if (!doCreate) {
        return -2;
    } else {
        datap = new MapData();
        datap->_mapName = mapName;
        datap->_mapId = allocMapId();

        // create a transaction and add new map record
        FDBTransaction* tr = nullptr;
        check(fdb_database_create_transaction(_dbp, &tr), "create_transaction");

        std::string key = std::string("map-") + datap->_mapId;

        std::string jsonData = R"({"name": ")" + mapName + R"("})";
        printf("using json string: %s\n", jsonData.c_str());

        // update the map database with key map-<id> --> json {name="foo"}
        fdb_transaction_set(tr,
                            reinterpret_cast<const uint8_t*>(key.data()) ,
                            key.length(),
                            reinterpret_cast<const uint8_t*>(jsonData.data()),
                            jsonData.length());

        // commit transaction and wait for 
        FDBFuture* commit = fdb_transaction_commit(tr);
        check(fdb_future_block_until_ready(commit), "block_commit");
        check(fdb_future_get_error(commit), "commit_error");
        fdb_future_destroy(commit);
        fdb_transaction_destroy(tr);

        // and update memory database.
        _maps[datap->_mapId] = datap;

        *datapp = datap;
        return 0;
    }
}

void
MapDb::mapDump() {
    std::map<std::string, MapData *>::iterator it;
    printf("dumping memory contents\n");
    for(it = _maps.begin(); it != _maps.end(); it++) {
        printf("Map name %s with id=%s\n",
               it->second->_mapName.c_str(), it->first.c_str());
    }
    printf("dumping complete\n");
}
