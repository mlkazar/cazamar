#define FDB_API_VERSION 730
#include <foundationdb/fdb_c.h>
#include <cstring>
#include <iostream>
#include <thread>

void check(fdb_error_t err, const char* step) {
    if (err) {
        std::cerr << step << " failed: " << fdb_get_error(err) << "\n";
        std::exit(1);
    }
}

int main() {
    check(fdb_select_api_version(FDB_API_VERSION), "select_api_version");
    check(fdb_setup_network(), "setup_network");

    // FoundationDB requires a dedicated background thread running its network event loop
    std::thread net_thread([]() {
        fdb_error_t error;
        error = fdb_run_network();
    });

    FDBDatabase* db = nullptr;
    check(fdb_create_database(nullptr, &db), "create_database");

    FDBTransaction* tr = nullptr;
    check(fdb_database_create_transaction(db, &tr), "create_transaction");

    // 1. Write a key-value pair
    const char* key = "hello";
    const char* val = "foundationdb";
    fdb_transaction_set(tr,
        reinterpret_cast<const uint8_t*>(key), std::strlen(key),
        reinterpret_cast<const uint8_t*>(val), std::strlen(val));

    FDBFuture* commit_fut = fdb_transaction_commit(tr);
    check(fdb_future_block_until_ready(commit_fut), "block_commit");
    check(fdb_future_get_error(commit_fut), "commit_error");
    fdb_future_destroy(commit_fut);

    // 2. Read the key back in a fresh transaction
    fdb_transaction_reset(tr);
    FDBFuture* get_fut = fdb_transaction_get(tr,
        reinterpret_cast<const uint8_t*>(key), std::strlen(key), 0);
    check(fdb_future_block_until_ready(get_fut), "block_get");
    check(fdb_future_get_error(get_fut), "get_error");

    fdb_bool_t present = 0;
    const uint8_t* out_val = nullptr;
    int out_len = 0;
    check(fdb_future_get_value(get_fut, &present, &out_val, &out_len), "get_value");

    if (present) {
        std::cout << "Success! Read back: "
                  << std::string(reinterpret_cast<const char*>(out_val), out_len) << "\n";
    } else {
        std::cerr << "Key not found!\n";
    }

    // 3. Clean up resources and shut down network loop
    fdb_future_destroy(get_fut);
    fdb_transaction_destroy(tr);
    fdb_database_destroy(db);
    check(fdb_stop_network(), "stop_network");
    net_thread.join();
    return 0;
}
