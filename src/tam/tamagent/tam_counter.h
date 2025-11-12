#ifndef BCM_TAM_COUNTER_H
#define BCM_TAM_COUNTER_H

#include "common.h"
#include "configuration.h"

using namespace std;
using namespace swss;

/*
 * Mirror on drop counter
 * */
class MODCounter{

public:
    MODCounter(const std::string& instance_id, Configuration *config);
    virtual ~MODCounter();

    void addCounter(TamModEntry &entry, TamModData &value);

private:

    void startModCounterThread();
    void endModCounterThread();
    void updateConfigChange();
    void modCounterThreadFunc();

    void updateCounter();
    void updateCounterDb(const TamModEntry &entry, TamModData &value);

private:
    // Thread
    bool m_run_counter_thread;

    std::shared_ptr<std::thread> m_counter_thread;

    std::mutex m_mutex;

    // TAM MOD entry cache
    std::unordered_map<TamModEntry, TamModData> m_entries;
    uint32_t m_entry_size = 10000;

    shared_ptr<DBConnector> m_counter_db;
    unique_ptr<Table> m_counter_table;

    Configuration *m_config;
    uint32_t m_timeout = 60;     // Aging time to delete mod data
    uint32_t m_counter_update_time = 1; // time second to update counter DB

    std::string m_instance_id;
};

#endif // BCM_TAM_COUNTER_H
