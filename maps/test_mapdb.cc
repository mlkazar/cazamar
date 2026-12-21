#include <cstdio>

#include "mapdb.h"

int
main(int argc, char **argv) {
    MapDb *dbp;
    int32_t code;

    printf("Starting test\n");
    dbp = new MapDb();
    dbp->setMaxId(10000);       // keep IDs high so we can delete
    code = dbp->init();
    if (code != 0) {
        printf("database create failed with code=%d\n", code);
        return -1;
    }

    printf("Map contents before add\n");
    dbp->mapDump();

    MapData *datap;

    code =  dbp->addMap(std::string("testmap0"), /* doCreate */ 1, &datap);
    printf("addmap code=%d\n", code);

    code =  dbp->addMap(std::string("testmap1"), /* doCreate */ 1, &datap);
    printf("addmap code=%d\n", code);

    printf("Map contents after add operations\n");
    dbp->mapDump();
}
